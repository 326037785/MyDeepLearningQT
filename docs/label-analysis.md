# Label Analysis

Plugins > Label Analysis opens the SG dialog only from the active SG TaskNode. The current task discriminator is `TaskNodeConfig::task == "sg"`. Other tasks remain disabled. The dialog is modal so the owning TaskNode binding cannot change while it is open. Non-modal navigation and result-to-annotation linkage remain future work.

The filter reads committed annotation **metadata only**. Unassigned follows existing Test semantics. Foreground class indices use the Task's ordered Class List; background and unannotated samples are excluded from region candidates. Annotated negatives contain no foreground candidate. Train + Val merges populations; the two comparison scopes retain independent groups. Candidate counts are sample counts, not region counts. No image I/O or feature calculation occurs on open or filter change.

## Feature extraction bridge

`SgAnalysisIndex::select()` determines the selected sample identities, dataset groups and foreground classes. Clicking **Analyze** builds a read-only snapshot of the selected samples, then runs `execute_sg_analysis()` via `QtConcurrent::run`. The application layer decodes source images with Core's image reader and calls `jocelin::analysis::sg::extract_region_features()`; feature mathematics remain exclusively in Core. The UI thread only updates progress and consumes the completed result. Filter controls and window close are disabled during execution; a failed image is reported with sample identity and does not discard successfully extracted records.

Each result record keeps `sample_index`, `sample_id`, `image_index=0`, `group` and the original `RegionFeatures` (including `class_id` and class-local `region_id`). These identities are associated in Qt, not duplicated inside Core's feature type. This phase supports the ordinary SG one-image sample. A bucket with multiple images has no defined per-image mapping for its single sample-level annotation and is explicitly reported as unsupported instead of duplicating the annotation into each image.

Class Statistics displays per-group/class distinct successful sample count, component count, occupied area sum (pixels) and counts of components with valid orientation, nonzero `lbp_centers`, or at least one GLCM direction having `pairs > 0`. The last column denotes **GLCM pair availability**, not GLCM correlation validity. Actual records are retained in the dialog for switching tabs without re-extraction. Changing a filter clears these records until Analyze is pressed again. No persistent feature cache or Statistical Analysis algorithms have been added; other tabs remain reserved for separability, distribution and outlier computations.

Implementation: `src/modules/label_analysis/application/sg_analysis_filter.*`, `sg_analysis_execution.*` and `src/modules/label_analysis/ui/sg_label_analysis_dialog.*`. The feature definition and validity contract are in Core `docs/sg-region-features.md`.
