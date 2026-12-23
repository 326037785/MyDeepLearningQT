# Label Analysis

Phase 1: Plugins > Label Analysis opens the SG dialog only from the active SG TaskNode. The current Qt task discriminator is TaskNodeConfig::task (sg), not a separate TaskEnum. Other tasks remain disabled. The dialog is modal for this phase to keep the task context stable; non-modal navigation and result-to-annotation linkage remain future work.

Filter uses committed annotation metadata only. Unassigned follows existing Test semantics. Foreground class indices follow the ordered class list; background and unannotated samples are excluded from region candidates. Annotated negatives contain no foreground candidate. Train + Val merges populations; vs. retains independent groups. Candidate counts are sample counts, not region counts. No image I/O or feature calculation occurs on open or filter change.

The result tabs are empty until the statistical backend is implemented. Analyze is intentionally disabled. Handcrafted features are the initial source; deep feature source is reserved, not implemented. Next phase: Core feature extraction and statistics, region-level identity, grouping, outlier ranking, clustering, and Qt result binding. Do not introduce dynamic plugin loading or modify training/inference semantics.
