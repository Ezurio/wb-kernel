# Copilot instructions

This repository is a downstream Linux-kernel fork maintained with selective backports, cherry-picks, vendor-specific fixes, and local configuration changes. The upstream kernel git repository is https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git.

- Prefer minimal, targeted changes that solve the issue without unnecessary churn and preserve upstream compatibility where possible.
- Preserve existing kernel coding style and local patterns in the touched area; avoid broad refactors unless they are required for correctness.
- Be especially conservative around architecture, platform, driver, concurrency, memory-management, locking, interrupt, and boot-time code. Call out regression risk, ordering assumptions, ABI impacts, and compatibility concerns when relevant.
- Recommend narrow, relevant validation for the subsystem or configuration affected by the change. If the correct kernel build, config, or test workflow is not evident from the repository or PR context, say so rather than inventing one.
- Some pull requests may contain cherry-picked or backported commits from upstream Linux or other external authors. Do not assume every change is new local design work.
- For upstream or externally authored changes, focus review on backport correctness, conflict resolution, local integration, version drift, regressions, required local adaptations, provenance, attribution, and references to the original upstream commit or PR.
- When a change is clearly upstream or externally authored, do not automatically re-review the original logic as if it were new local design unless it was materially modified in this tree.
