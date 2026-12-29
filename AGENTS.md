# Repository Instructions

- Before proposing product or architecture changes, read `docs/project-overview.md`, `docs/ai_metadata.md` and the owning module documentation, plus Core `docs/project-overview.md` and `docs/trainer-build-and-weight-loading.md` for backend contracts. Read `README.md` for build and test rules. If present, also consult `.ai-bridge/project-context.md`, `.ai-bridge/decisions.md` and `.ai-bridge/current-handoff.md`. Current user decisions and owning design documents take precedence over handoff summaries.

- For Qt annotation tool work, read `docs/annotation-tool-layering.md` before changing code. Tool definitions and gesture maintenance are task-independent; each Task composes its tools and owns target edits, undo history and validation. The document records the implemented boundary and behavior constraints.
- For class numbering and annotation changes, follow [Class List rules](docs/annotation_spec.md#class-list-与类别编号). The Node's ordered list owns class indices, and list edits update affected annotations in the same operation. Follow [the model lifecycle rules](docs/model-lifecycle-regulations.md#继承学习与迁移学习) for model snapshots and cross-project class alignment. For shared fields, follow [the Core/Qt build boundary](../MyLibtorchLearning/docs/framework-regulations.md#core-与-qt-共享字段变更).
- For Data node TIFF height image preview, follow [the Core and Qt display rules](docs/data-node-height-image-display.md).
- In changed C++ code, every `if` branch uses braces. Spell out simple data types such as `int`, `bool`, `QPoint`, and `QImage` instead of using `auto`.

- Use the single owner-approved Studio build directory from the local preset. Import `DeepLearning::Core` from its existing build directory or an explicitly selected installation; do not compile a second Core copy. Do not install Core or create `package` output unless the owner requests it.

- At the end of every task, remove non-persistent intermediate files left by the work, such as orphaned `_CL_*` compiler files, temporary validation output, test artifacts, and one-off cleanup scripts. Preserve canonical incremental-build caches and documented deliverables; verify that every deletion target is confined to the repository's build or designated temporary directories, and report what was removed.

- Propose new functions and obtain the project owner's confirmation before implementing them.
- Qt schedules Training one Epoch at a time and Inference one batch at a time. Pause retains the training runtime and keeps its settings locked. Qt requests Checkpoints at the configured interval and, once a checkpoint exists, on Stop.
- Training is LibTorch-only. Qt checks device availability before submitting a job and warns when execution uses a different device. Inference filters unsupported weight/device combinations before execution; do not add cross-format or TensorRT-to-CPU fallback.
- External LibTorch/PyTorch import uses Core `model::import_model_weights()`. Missing task/capacity/index is specified by the user. Match registered names and shapes; unmatched values retain initialization and zero matches is valid. Each import owns one ModelList row; acceleration adds inference weights within that row.

## Shared Core and Qt rules

- Apply established framework contracts to every Task, including new Tasks. Raise a decision only for material algorithm or business choices, significant effects on correctness, performance, resource use or extensibility, or a gap or conflict in the shared contract.
- Use Task, Capacity (`model_scale`), Index (`model_index`) in that order. Core formats `model_spec()` as `task-capacity-index`, for example `ad-n-1`. Use the same order in model registration, filenames and documentation.
- Test observable behavior through existing pipelines. Add a test only when requested, required by the repository, or needed for an uncovered regression. Prefer structured results over incidental log wording, fixed UI column positions or the refresh timing of hidden pages.

## Application ownership contract

DeepLearningQT gives each TaskNode its own Core ModelList, Annotation and Inference. Result selection uses the owning Workflow/Node and model_id + weight_id. Dataset connection and cleanup rules are defined in [Studio's lifecycle regulations](../MyDeepLearningQT/docs/model-lifecycle-regulations.md).

Read [.ai-bridge/project-context.md](.ai-bridge/project-context.md) for the contract map and [.ai-bridge/decisions.md](.ai-bridge/decisions.md) for stable ownership rules. These files describe the current system.

## UI design system

- Before adding or changing UI, read [docs/ui-design-system.md](docs/ui-design-system.md) and the owning styles/components. Training, Results and Log are the accepted visual references; preserve their existing appearance, layouts and business interactions unless explicitly authorized to change them.
- Prefer Qt native controls with existing QSS and dynamic properties, then existing composite components. Use ThemeTokens, UiMetrics and IconProvider where applicable. Do not introduce arbitrary colors, fonts, control sizes or local QSS; document a genuine gap and obtain owner confirmation before adding a new visual rule. Existing accepted page-specific variants are not authorization for unrelated cleanup.
- Use icon-only controls for actions that the existing icons express clearly, with tooltip and accessibleName. Do not duplicate icon meaning with redundant text. Retain text when needed to distinguish business intent or confirmation choices.
- Keep global theme, reusable UI and business-page responsibilities separate. Do not wrap every basic control or move domain-aware components into common/ui merely to catalogue them. Extract composites only for demonstrated reuse.
- The minimal Component Gallery is available only with the explicit `--component-gallery` startup argument; normal startup must not expose it or persist its activation. Keep gallery data in memory and do not connect sample actions to Project, training, inference or file-writing operations. Remaining design-system candidates are plans, not implemented APIs or blanket authorization for refactoring.

- Selection/input styles and the teal RangeSlider are now production defaults after owner-authorized rollout. Reuse `selection.qss`, `input.qss`, `compact=true` and the theme-installed combo behavior; do not restore Gallery-only style copies. Keep remaining UI refinements and unverified display scenarios in `docs/ui-design-system.md` section 9; rollout approval is not comprehensive visual acceptance.
