// SPDX-License-Identifier: ISC
/*
 * Per-country TX power limit table loader. The binary table is generated
 * from the MediaTek "TxPwrLimit_*.dat" text file by txpwr-dat2bin.py.
 *
 * File layout (little endian):
 *   struct txpwr_bin_hdr
 *   n_cc x { struct txpwr_bin_cc, n_ch x struct txpwr_bin_ch }
 *
 * Each country/channel is the MT_SKU_POWER_LIMIT byte array sent to the
 * firmware with MCU_CE_CMD_SET_RATE_TX_POWER, in 0.5 dBm units.
 */

#include <linux/ctype.h>
#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/string.h>
#include "mt76.h"
#include "mt76_connac_mcu.h"
#include "mt76_connac_txpwr.h"

MODULE_FIRMWARE(MT7921_TXPWR_LIMIT);

#define TXPWR_BIN_MAGIC		"TXPL"
#define TXPWR_BIN_VERSION	1
#define TXPWR_DAT_MAX_CC	16
#define TXPWR_DAT_MAX_CH	80
#define TXPWR_DAT_NO_LIMIT	127

struct txpwr_bin_hdr {
	char magic[4];
	u8 ver;
	u8 n_cc;
	__le16 rsv;
} __packed;

struct txpwr_bin_cc {
	char alpha2[2];
	u8 n_ch;
	u8 rsv;
} __packed;

struct txpwr_bin_ch {
	u8 ch;
	s8 pwr[MT_SKU_POWER_LIMIT];
} __packed;

struct txpwr_cc {
	char alpha2[2];
	u8 n_ch;
	u8 ch_idx[256]; /* channel number -> slot + 1, 0 = not present */
	s8 pwr[TXPWR_DAT_MAX_CH][MT_SKU_POWER_LIMIT];
};

struct mt76_connac_txpwr_dat {
	u8 n_cc;
	struct txpwr_cc *cc[TXPWR_DAT_MAX_CC];
};

static void txpwr_dat_free(struct mt76_connac_txpwr_dat *tbl)
{
	int i;

	for (i = 0; i < tbl->n_cc; i++)
		kvfree(tbl->cc[i]);
	kfree(tbl);
}

static void txpwr_dat_release(void *data)
{
	txpwr_dat_free(data);
}

static struct txpwr_cc *
txpwr_find_cc(struct mt76_connac_txpwr_dat *tbl, const char *alpha2)
{
	int i;

	for (i = 0; i < tbl->n_cc; i++)
		if (!memcmp(tbl->cc[i]->alpha2, alpha2, 2))
			return tbl->cc[i];

	return NULL;
}

static int txpwr_parse(struct mt76_connac_txpwr_dat *tbl, const u8 *buf,
		       size_t len)
{
	const struct txpwr_bin_hdr *hdr = (const void *)buf;
	int i, j;

	if (len < sizeof(*hdr) ||
	    memcmp(hdr->magic, TXPWR_BIN_MAGIC, sizeof(hdr->magic)) ||
	    hdr->ver != TXPWR_BIN_VERSION || hdr->n_cc > TXPWR_DAT_MAX_CC)
		return -EINVAL;

	buf += sizeof(*hdr);
	len -= sizeof(*hdr);

	for (i = 0; i < hdr->n_cc; i++) {
		const struct txpwr_bin_cc *bcc = (const void *)buf;
		struct txpwr_cc *cc;

		if (len < sizeof(*bcc) || bcc->n_ch > TXPWR_DAT_MAX_CH ||
		    len - sizeof(*bcc) < bcc->n_ch * sizeof(struct txpwr_bin_ch) ||
		    txpwr_find_cc(tbl, bcc->alpha2))
			return -EINVAL;

		cc = kvzalloc(sizeof(*cc), GFP_KERNEL);
		if (!cc)
			return -ENOMEM;

		memcpy(cc->alpha2, bcc->alpha2, sizeof(cc->alpha2));
		tbl->cc[tbl->n_cc++] = cc;

		buf += sizeof(*bcc);
		len -= sizeof(*bcc);

		for (j = 0; j < bcc->n_ch; j++) {
			const struct txpwr_bin_ch *bch = (const void *)buf;

			if (!bch->ch || cc->ch_idx[bch->ch])
				return -EINVAL;

			memcpy(cc->pwr[cc->n_ch], bch->pwr, MT_SKU_POWER_LIMIT);
			cc->ch_idx[bch->ch] = ++cc->n_ch;

			buf += sizeof(*bch);
			len -= sizeof(*bch);
		}
	}

	return len ? -EINVAL : 0;
}

int mt76_connac_txpwr_dat_load(struct mt76_dev *dev, const char *name)
{
	struct mt76_connac_txpwr_dat *tbl;
	const struct firmware *fw;
	int ret;

	if (dev->txpwr_dat)
		return 0;

	ret = request_firmware_direct(&fw, name, dev->dev);
	if (ret)
		return ret;

	tbl = kzalloc(sizeof(*tbl), GFP_KERNEL);
	if (!tbl) {
		release_firmware(fw);
		return -ENOMEM;
	}

	ret = txpwr_parse(tbl, fw->data, fw->size);
	release_firmware(fw);
	if (!ret && !tbl->n_cc)
		ret = -EINVAL;
	if (ret) {
		txpwr_dat_free(tbl);
		return ret;
	}

	ret = devm_add_action_or_reset(dev->dev, txpwr_dat_release, tbl);
	if (ret)
		return ret;

	dev->txpwr_dat = tbl;
	dev_info(dev->dev, "TxPwrLimit: loaded %u countries from %s\n",
		 tbl->n_cc, name);

	return 0;
}
EXPORT_SYMBOL_GPL(mt76_connac_txpwr_dat_load);

/* The table and a configured country in it are mandatory */
int mt76_connac_txpwr_dat_init(struct mt76_dev *dev, const char *name)
{
	char country[3];
	int ret;

	if (!mt76_connac_txpwr_get_country(dev, country)) {
		dev_err(dev->dev,
			"no valid regdomain set (DT summit,regdomain or module parameter)\n");
		return -EINVAL;
	}

	ret = mt76_connac_txpwr_dat_load(dev, name);
	if (ret) {
		dev_err(dev->dev, "failed to load %s (%d)\n", name, ret);
		return ret;
	}

	if (!txpwr_find_cc(dev->txpwr_dat, country)) {
		dev_err(dev->dev, "country %s not found in %s\n", country, name);
		return -EINVAL;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mt76_connac_txpwr_dat_init);

void mt76_connac_txpwr_dat_apply(struct mt76_dev *dev, enum nl80211_band band,
				 u8 channel, s8 *sku)
{
	struct mt76_connac_txpwr_dat *tbl = dev->txpwr_dat;
	struct txpwr_cc *cc;
	char country[3];
	const s8 *pwr;
	int i;

	/* the table has no 6 GHz data */
	if (!tbl || band == NL80211_BAND_6GHZ)
		return;

	cc = txpwr_find_cc(tbl, dev->alpha2);
	if (!cc && mt76_connac_txpwr_get_country(dev, country))
		cc = txpwr_find_cc(tbl, country);
	if (!cc || !cc->ch_idx[channel])
		return;

	pwr = cc->pwr[cc->ch_idx[channel] - 1];
	for (i = 0; i < MT_SKU_POWER_LIMIT; i++) {
		if (pwr[i] == TXPWR_DAT_NO_LIMIT)
			continue;

		sku[i] = min_t(s8, pwr[i], sku[i]);
	}
}
EXPORT_SYMBOL_GPL(mt76_connac_txpwr_dat_apply);

static char regdomain[3];
module_param_string(regdomain, regdomain, sizeof(regdomain), 0400);
MODULE_PARM_DESC(regdomain, "Regulatory domain/country code (e.g. US)");

/* the DT property overrides the module parameter */
static bool txpwr_get_country(struct mt76_dev *dev, char *country)
{
	struct device_node *np = dev->dev->of_node;
	const char *domain;

	country[0] = 0;
	if (regdomain[0])
		memcpy(country, regdomain, 2);

	if (np && !of_property_read_string(np, "summit,regdomain", &domain) &&
	    strnlen(domain, 3) == 2)
		memcpy(country, domain, 2);

	country[2] = 0;

	return country[0];
}

bool mt76_connac_txpwr_get_country(struct mt76_dev *dev, char *country)
{
	return txpwr_get_country(dev, country) &&
	       isupper(country[0]) && isupper(country[1]);
}
EXPORT_SYMBOL_GPL(mt76_connac_txpwr_get_country);

void mt76_connac_txpwr_set_country(struct mt76_dev *dev)
{
	char country[3];
	int ret;

	if (!txpwr_get_country(dev, country))
		return;

	if (!isupper(country[0]) || !isupper(country[1])) {
		dev_err(dev->dev, "invalid regulatory domain '%s'\n", country);
		return;
	}

	ret = regulatory_hint(dev->hw->wiphy, country);
	if (ret)
		dev_err(dev->dev, "failed to set regulatory domain %s (%d)\n",
			country, ret);
}
EXPORT_SYMBOL_GPL(mt76_connac_txpwr_set_country);
