/* SPDX-License-Identifier: ISC */
#ifndef __MT76_CONNAC_TXPWR_H
#define __MT76_CONNAC_TXPWR_H

#include "mt76.h"

#define MT7921_TXPWR_LIMIT	"mediatek/TxPwrLimit_MT79x1.bin"

int mt76_connac_txpwr_dat_load(struct mt76_dev *dev, const char *name);
int mt76_connac_txpwr_dat_init(struct mt76_dev *dev, const char *name);
void mt76_connac_txpwr_dat_apply(struct mt76_dev *dev,
				 enum nl80211_band band, u8 channel,
				 s8 *sku);
void mt76_connac_txpwr_set_country(struct mt76_dev *dev);
bool mt76_connac_txpwr_get_country(struct mt76_dev *dev, char *country);

#endif /* __MT76_CONNAC_TXPWR_H */
