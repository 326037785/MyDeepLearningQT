# DeepLearning Studio

DeepLearning Studio is the Qt 5 desktop frontend for `DeepLearning::Core`. The
application organizes one concrete vision workflow:

1. create or open a project;
2. connect a `DataNode` to one or more `TaskNode` branches;
3. open the Task workspace;
4. select data, annotate, split, train, infer, and inspect results.

The frontend imports the exported backend library from its existing build or an
explicit installation. It does not compile backend sources or invoke the CLI.

## Domain boundary

`Dataset` owns only the raw asset inventory and stable sample structure:

- source directory;
- imported item path, decode/file validity, error, and stable sample id;
- `bucket_capacity`.

`Task` owns every task-specific decision and artifact:

- Task–Capacity–Index model specification;
- training and inference settings;
- `TaskDatasetBinding` sample selection, class schema, annotations, split,
  preprocessing and derived runtime quality findings;
- result references and running/paused/stopped/completed/failed/imported model state.

**ModelList**: Each TaskNode owns one Core ModelList containing its models,
lineage and LibTorch/ONNX/OpenVINO/TensorRT weight branches. Training and Inference
use that list. The active training id and checkpoint refer to the same model row.

**Training completion**: Paused registers last.pt for Resume and Infer. Completed
registers best.pt for Infer. Stopped ends the run and registers an available best.pt
from completed epochs for Infer. Resume accepts Paused models with valid LibTorch
training checkpoints. Stopping a new run before its first checkpoint discards its model row and run directory.

**Project loading**: ProjectManager rejects malformed structures and metadata.
Missing weight files produce diagnostics while the Project opens readably.
A missing model_list.json opens its TaskNode with an empty ModelList and retained
inference references. Qt asks before cleaning up missing dependencies.

## Object detection and shared annotation UI

Classification, semantic segmentation and object detection are available Task
branches. OD uses the existing Core LibTorch pipeline, Task-owned classes and
ModelList, box annotation, training, inference and typed result persistence. Its
current input contract is one image per sample; explicitly reviewed empty images
are valid negative samples. OD inference accepts supported LibTorch, ONNX and
OpenVINO branches. The backend and device determine runtime availability.

OD offers Model 0 at capacity N for YOLOv8n and Model 1 at capacity N for
YOLO26n. Select the corresponding weight branch in ModelList to run inference.
YOLO26n uses the one-to-one Top-K output and its results show the
effective confidence threshold and detection limit.

Open **Training → Data augmentation** to configure the global probability and
enabled operators. Select a row to preview its effect on the built-in image or
one bound sample. Drag the divider to compare the images. Each training sample
uses at most one operator. Validation and inference keep deterministic preprocessing.

SG and OD compose one Classes panel for add/rename/delete interactions. SG keeps
pixel, lock and ordering behavior in its own adapter; OD keeps box edits in its
adapter. Sample browsing, split menus and result inspection use shared UI modules.
The annotation save preference applies across tasks. See
[annotation rules](docs/annotation_spec.md) and
[UI component boundaries](docs/annotation-tool-layering.md).

Only selected, annotated Train and Validation samples enter Core training
requests. Samples default to Test and stay out of training until reassigned.
Prediction may use any split without requiring annotation.

## Binding and result ownership

Each TaskNode owns its Annotation, Core ModelList and Inference results. Within
that Node, model_id + weight_id locates one latest result. Annotation, Inference
and Results share the current Model/Weight selection.

Disconnect retains the Task's sample/bucket binding and assets. Reconnect compares
sample ids, ordered complete image paths and bucket capacity before adding an
edge. Confirmed DataNode deletion/replacement clears samples and Inference only
for currently connected Tasks. Task settings, classes, ModelList and weights
remain. References save successfully before Node files are removed.

The usage rules are in [ModelList and Inference regulations](docs/model-lifecycle-regulations.md).
Project and persistence definitions are in [project_spec.md](docs/project_spec.md).
AI bridge entry points are in [.ai-bridge/project-context.md](.ai-bridge/project-context.md).

## UI composition

`MainWindow` provides the application shell and mounts pages and Docks. Project,
workflow, model actions, execution, settings and activity logging live in their own modules.
Features create their own actions and views, use Qt menus/toolbars, and connect
through explicit dependencies. Business state remains in the existing domain
objects. See [module rules](docs/adding-modules.md) and the
[modularization plan](docs/ui-modularization-plan.md) for extension boundaries.

## Build

Use Visual Studio 2022, Qt 5.15 with Linguist tools and C++17. Each checkout has one
approved Studio build directory. It defaults to `build`; override
`STUDIO_REQUIRED_BUILD_DIRECTORY` in a local preset to use another approved
location. The GPU checkout uses `MyDeepLearningQT` inside the repository, with
`DeepLearningStudio.sln` as its Visual Studio entrypoint.

Core must be built first. Set `DeepLearning_DIR` to the existing Core build
directory containing its exported `DeepLearningConfig.cmake`. Release Studio
links `DeepLearning::Core` and inherits its dependencies; Integration Studio
links `DeepLearning::Integration` from Core's Integration build. Studio uses that
Core build directly. An explicitly selected Core installation is supported
through its `lib/cmake/DeepLearning` directory.

Keep local Qt, Torch, OpenCV and CUDA paths in an untracked
`CMakeUserPresets.json`. If the local preset uses a build directory other than
`build`, add that directory to `.git/info/exclude`. With the GPU machine's local presets configured:

```powershell
cmake --preset gpu-vs2022
cmake --build --preset gpu-vs2022-release
& .\scripts\verify_release_clean.ps1 -ReleaseDirectory .\MyDeepLearningQT\Release
```

For Studio/Core joint debugging, set `CMAKE_CONFIGURATION_TYPES` to
`Release;Integration` in both local presets. Build Core's `DeepLearningIntegration`
target in Integration first, then configure and build Studio so its executable
and runtime dependencies are deployed to Core's Integration directory:

```powershell
# Core
cmake --preset gpu-vs2022
cmake --build --preset gpu-vs2022-integration

# Studio
cmake --preset gpu-vs2022
cmake --build --preset gpu-vs2022-integration
```

Open `DeepLearningStudio.sln`, select `Integration | x64` and run
`DeepLearningStudio` with F5. Core's `DeepLearningIntegration` project also uses
`DeepLearningStudio.exe` in that directory as its Visual Studio debug command, so
Core can be debugged by pressing F5 on `DeepLearningIntegration`. Stop Studio
before rebuilding Core's DLL. After the first Studio Integration build, changes
to Core sources only require rebuilding `DeepLearningIntegration` in Core and
starting Studio again; Studio does not need to be rebuilt. Rebuild Studio after
changes to the binary interface, shared inline code, templates or class layouts.

Studio's Integration executable and PDB are in `<Core build>/Integration`,
together with `DeepLearningIntegration.dll` and its PDB. Studio does not copy
`DeepLearningIntegration.dll`. Integration uses `/Od /Zi /DNDEBUG`,
`/DEBUG:FULL`, the `/MD` runtime and Release third-party SDK libraries; Core's
static libraries, tests and examples are excluded from its Integration default
build. For an optimized build, configure both repositories with the
`gpu-vs2022-integration-o2` local preset (`/O2 /Zi /DNDEBUG`) and reconfigure with
`gpu-vs2022` to restore `/Od`; both variants retain debug symbols.

For manual configuration, use `cmake -S . -B <approved-build-directory>` and set
`STUDIO_REQUIRED_BUILD_DIRECTORY`, `Qt5_DIR`, `DeepLearning_DIR`, `Torch_DIR` and
`OpenCV_DIR` for the selected environment. Do not replace shared defaults with
the paths from a specific workstation.

The product executable and deployed runtime files live under `<build>/Release`.
Static libraries stay under `<build>/.build-artifacts`; test executables and their
runtime files stay under `<build>/.test-artifacts/Release`. Test programs and
`Qt5Test.dll` must not enter the product directory.

The root CMake file owns dependencies, common build settings, runtime deployment
and CTest. Application targets live in `src/CMakeLists.txt`; the test targets
live in `test/CMakeLists.txt`. Their compiler and Qt autogen intermediates stay
under `<build>/src` and `<build>/test`, while the output paths above remain fixed.

## Tests

New configurations default to `BUILD_TESTING=OFF`. With testing enabled, the
test executables remain outside the default build. Build the target for the
specific behavior under investigation, then select its cases by name. For
example, to check ROI geometry and Task data integrity in the existing Studio
build directory, run

```powershell
cmake --preset gpu-vs2022 -DBUILD_TESTING=ON
cmake --build --preset gpu-vs2022-release --target dataset_visual_test task_workspace_service_test
ctest --preset gpu-vs2022-release -R '^(rectangle_roi|task_workspace_domain|task_sample_scope)$' --output-on-failure
```

Keep persistent checks for high-impact failures such as lost annotations,
cross-node writes or training data leakage. Reuse the existing targets.
Remove one-off diagnostics after verification. Confirm requirements against
the current product decisions and owning documents before interpreting a
failure. Retire obsolete assertions without adding compatibility code to Studio.

Use manual acceptance for layout, captions and routine interactions. Run the
OD training, conversion and project reload scenarios only for dedicated
integration checks. The available targets and case names are in
[test/CMakeLists.txt](test/CMakeLists.txt).

## Startup and language

The File menu and home toolbar share the project actions. Existing workflow
templates are available under File > New from Template. Recent projects can be
opened from the menu or by double-clicking a row on the home page.

Choose English or Simplified Chinese from the home toolbar or Settings >
Preferences... > Language. The selection is saved and takes effect after
restarting. Chinese
currently covers the home page, menus, and project dialogs; task workspaces
remain in English. The Qt Linguist catalog is
`resources/translations/studio_zh_CN.ts`; the build compiles and embeds it.

**Preferences**: Settings > Preferences... contains a Language submenu and a
peer Auto-save annotations checkable item. The toolbar Settings button opens
the same menu. Auto-save defaults to off, takes effect immediately and remembers
the user's choice. SG and OD share the component confirmation policy when switching
samples, pages, nodes, workflows or projects. Enabled means save directly; disabled
means offer Save, Discard and Cancel. Project saving writes the committed data
through the existing persistence flow.

Diagnostics are written as UTF-8 session files under `logs/` beside the executable
(`MyDeepLearningQT/Release/logs` in the current build). Activity logs follow the
application directory and do not use AppData. View > Activity Log opens the
file in a separate window; logs do not occupy a workspace Dock or training-page
summary row. View training log opens the selected model's `training.log` in its
asset directory. After a resume it opens the latest numbered child run with a log.
Older projects can still read `runs/<run_id>/training.log`. Progress, curves and
business results remain in their workspaces.

## Default training weights

Studio looks for `pretrained_model/<task>/<task>_<capacity>_<index>_net.pt` beside
`DeepLearningStudio.exe`. The build copies the project's `pretrained_model` directory
alongside `platforms`. Keep these local files with the deployment when distributing it.
Removing a source file does not delete a previously deployed copy.

Use `sg`, `od` or `cl` (Core `cls`) for the task, a capacity such as `medium`, and
a two-digit index. For example, `sg/sg_medium_01_net.pt` contains a PyTorch tensor
dictionary keyed by Core parameter and buffer names. New training loads matching
names and shapes, including class outputs. Missing or incompatible tensors keep
their initial values. An absent file or zero matches keeps constructor initialization. Explicit inheritance, transfer and resume use the selected source.

## Runtime dependencies

- Core's exported targets select the matching LibTorch, OpenCV, ONNX Runtime and
  MSVC OpenMP dependencies. Do not maintain a second Core link-library list here.
- Deploy the selected LibTorch SDK's runtime DLLs, including its CUDA/cuDNN,
  `uv.dll` when present, and required `libiomp5md.dll`. These bundled DLLs take
  precedence over a different CUDA Toolkit runtime during deployment.
- Deploy the selected OpenCV runtime DLLs, including its video I/O plugin, and
  Qt's platform and image-format plugins alongside the product.
- VTK, oneTBB and libuv SDK packages are not direct Studio dependencies. Older
  distributions may still need their DLLs: `VTK_RUNTIME_DIR`, `TBB_RUNTIME_DIR`
  and `LIBUV_RUNTIME_DIR` remain optional deployment hints. Their package
  location variables can still supply those defaults. When those configuration
  files exist, CMake also loads their imported target descriptions for older
  OpenCV exports that name those dependencies.
- SVG icons are compiled into Qt resources and rendered through QtSvg.

## Documentation

- [Qt UI modularization plan](docs/ui-modularization-plan.md): implemented boundaries, validation records, and remaining extension options.
- `docs/node_identity.md`: persistent Node identity, runtime Task identity, sample identity and ownership.
- `docs/annotation_spec.md`: Node-wise Annotation persistence and task-wise target rules.
- `docs/annotation-import-and-storage.md`: import boundaries, Node assets and recovery.

- `docs/project-overview.md`: elementary Qt/backend ownership and module boundaries.
- `docs/ai_metadata.md`: Qt consumption rules for `DeepLearning` sample metadata.
- `docs/adding-modules.md`: dependency-ordered guide for adding model variants, task modules and persisted fields, with examples.
