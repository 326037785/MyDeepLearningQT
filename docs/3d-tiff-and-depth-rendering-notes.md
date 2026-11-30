# 3D 模块图像（TIFF/深度图/高度图）与点云渲染诊断备忘

本文记录在调研当前代码库对 `.tif` / `.tiff` 支持状态时发现的底层能力、现有 2D 管线限制，以及未来接入 **3D 模块（高度图、深度图、点云）** 时需要关注的改造点。

---

## 1. 当前库与代码对 TIFF 的支持现状

### 1.1 底层编解码库已就绪（针对常规 8-bit 单页 TIFF）

- **Qt 5.15.2 前端**：
  - [CMakeLists.txt](../CMakeLists.txt#L110-L116) 中的 `studio_copy_runtime` 会把 `qtiff.dll` 部署到可执行文件旁的 `imageformats/` 目录（当前 `MyDeepLearningQT/Release/imageformats/qtiff.dll` 已存在）。
  - 检查 `qtiff.dll` 导入表可知，其静态内嵌了 `LIBTIFF, Version 4.1.0`，仅依赖 `Qt5Gui.dll`、`Qt5Core.dll` 及系统/MSVC CRT，不依赖外部第三方 `libtiff` DLL。
- **OpenCV 4.14.0 与 `DeepLearning::Core` 后端**：
  - OpenCV 安装包 `cvconfig.h` 已启用 `#define HAVE_TIFF`，`opencv_world4140.dll` 内嵌 `libtiff` 并已随构建部署至 `MyDeepLearningQT/Release/`。
  - Core 统一通过 `jocelin::processor::read_image_file()` 读取文件字节流后调用 `cv::imdecode(encoded, flags)`（支持 UTF-8 路径，不依赖扩展名）。

### 1.2 前端与后端现有 2D 链路

- **导入与质量校验**：[dataset_import_dialog.cpp](../src/modules/workflow/ui/dataset/dataset_import_dialog.cpp#L136-L141) 使用 `*.*` 选择文件，[dataset_import_service.cpp](../src/modules/workflow/application/dataset_import_service.cpp#L120-L128) 与 [task_workspace_service.cpp](../src/modules/task/application/task_workspace_service.cpp#L437-L441) 通过 `QImageReader` + `setDecideFormatFromContent(true)` 检测 `canRead()`。因此常规单页 8-bit `.tif` / `.tiff` 可以直接导入并进入现有标注、训练、推理和结果展示链路。
- **显示差异点（当前代码中的不一致处）**：
  - [detection_annotation.cpp](../src/modules/task/ui/annotation/od/detection_annotation.cpp#L343-L347) 与 [image_result_canvas.cpp](../src/modules/task/ui/results/image_result_canvas.cpp#L50-L59) 使用 `QImageReader` 并开启 `setAutoTransform(true)`，与 OpenCV 4 `cv::imdecode` 默认应用 EXIF 方向的行为一致。
  - [segmentation_annotation.cpp](../src/modules/task/ui/annotation/sg/segmentation_annotation.cpp#L291)（`MaskCanvas::load`）、[classification_annotation.cpp](../src/modules/task/ui/annotation/cls/classification_annotation.cpp#L407)（`ClassificationAnnotationWidget::load_row`）与 [results_workspace.cpp](../src/modules/task/ui/pages/results_workspace.cpp#L483) 的分类预览直接调用 `QImage(path)`，未开启 `setAutoTransform(true)` 和 `setDecideFormatFromContent(true)`。

---

## 2. 面向未来 3D 模块的诊断原因（为什么现有 2D 链路不够用）

在未来的 3D 模块规划中，**高度图、深度图、点云**均归属 3D 模块：
- 高度图 / 深度图（常见 16-bit 无符号整型 `CV_16U` 或 32-bit 浮点 `CV_32F` TIFF）需要经过动态范围归一化处理（如按 $v_{\min}, v_{\max}$ 做线性拉伸映射，附带可选的伪彩色渲染）；
- 点云文件则由 **VTK** 负责渲染。

当前前端 2D 管线在以下 3 个环节会限制上述 3D 场景（Core 侧未来将通过独立的 `CL3D` / `SG3D`、`CLRGBD` / `SGRGBD` 等版本模块各自处理，不改变现有 2D 管线语义）：

### 2.1 高位深与浮点 TIFF 在 Qt 侧无法直接正确显示

1. **格式解码限制**：Qt 5.15 自带的 `qtiff.dll`（libtiff 4.1.0）主要面向常规 8-bit 图像；32-bit float TIFF 等非常规像素格式无法直接解码为可显示的 `QImage`。
2. **缺少动态范围拉伸与伪彩色渲染**：即使读入 16-bit 灰度 TIFF，Qt 默认直接显示会丢失局部对比度（例如有效值集中在窄区间或低 12 位时画面偏暗甚至全黑），也没有内置的：
   - 归一化线性映射：`value / ((v_max - v_min) + eps)`（若存在非零下界偏移，实际渲染通常需先减去 `v_min`，即 `(value - v_min) / ((v_max - v_min) + eps)`）；
   - 无效值/NaN 掩码处理与是否启用伪彩色（Colormap）切换；
   - 对应的 `QImage` 缓存刷新机制（当用户调整 `v_min` / `v_max` 或切换灰度/伪彩色时只重绘显示映射，不改变原始高度/深度矩阵）。

### 2.2 DataNode 样本导入与质量校验强绑定 `QImageReader::canRead()`

- [dataset_import_service.cpp](../src/modules/workflow/application/dataset_import_service.cpp#L120-L128)、[task_workspace_service.cpp](../src/modules/task/application/task_workspace_service.cpp#L437-L441) 与 [annotation_samples.cpp](../src/modules/task/ui/samples/annotation_samples.cpp#L15-L17) 目前用 `QImageReader::canRead()` 判断数据集样本是否有效。
- 这会带来两个后果：
  1. **点云文件（如 `.ply` / `.pcd` / `.obj` / `.las` 等）**在当前 `DataNode` 导入时一定会被 `QImageReader` 判定为 `"Unsupported or damaged image"`（`valid = false`）。
  2. **32-bit float 或 Qt `qtiff.dll` 不支持的 TIFF 高度/深度图**在 `DataNode` 导入阶段也会被 `QImageReader::canRead()` 拒掉，即使 OpenCV 4.14.0 后端实际上能解码它们。

### 2.3 单页与多源输入契约

- 当前 `QImageReader::read()` 和 `read_image_file()` 均默认只读取第 1 页；若未来存在多页 TIFF（例如同时包含多通道/多视角高度信息）或一个 3D 样本同时由“高度图 + 2D 纹理图/掩码”或“点云 + 视角配置”组成（如 `CLRGBD` / `SGRGBD`），需要配合 `DatasetConfig::bucket_capacity` 与 `TaskDatasetBinding` 的校验边界做专门设计。

---

## 3. 未来接入 3D 模块时的设计建议清单

1. **样本导入与校验分层（解耦 `QImageReader` 单一判定）**：
   - DataNode 导入校验与 Task 质量检查需支持按资产类型分流：
     - 常规 2D 图像：继续走 `QImageReader`（并建议将 `MaskCanvas`、`ClassificationAnnotationWidget`、`ResultsWorkspace` 统一补齐 `setDecideFormatFromContent(true)` 与 `setAutoTransform(true)`）。
     - 3D 栅格图（高度图 / 深度图 TIFF）：若 `QImageReader` 无法识别，改为使用 OpenCV `cv::imdecode(..., cv::IMREAD_UNCHANGED)`（`opencv_world4140.dll` 已具备 `HAVE_TIFF`）验证是否为合法 2D 数值矩阵并读取尺寸与位深信息。
     - 点云文件：按文件扩展名 + 轻量头校验（或 VTK Reader `CanReadFile`）判定有效性，不再依赖 `QImageReader`。
2. **高度图 / 深度图显示管线（独立于训练 Tensor 归一化）**：
   - 保留原始 `cv::Mat`（`CV_16U` / `CV_32F`）或按需解码的原始数值缓冲，与渲染视图分离：
     - 显示前先统计或读取 `v_min`、`v_max`（支持自动 Min-Max、分位数裁剪或用户手动固定范围），处理 NaN / 无效背景值后映射到 `[0, 1]`（即基于 `v_max - v_min + eps` 的归一化表达式，注意是否需要减去 `v_min` 作为基准偏移）；
     - 提供 **灰度 / 伪彩色（Colormap，如 Jet / Turbo / Viridis 等 LUT）** 渲染开关，最终输出 8-bit `QImage` 给画布显示；
     - 标注坐标系（如像素分割 Region 或 Box）仍严格保持在原始高度图/深度图的像素尺寸上，不因伪彩色或对比度拉伸改变几何坐标。
3. **Core 侧 3D 模块数据契约（`CL3D` / `SG3D` / `CLRGBD` / `SGRGBD`）**：
   - 未来的 `CL3D`、`SG3D`、`CLRGBD`、`SGRGBD` 等版本在各自独立的 Dataset / Preprocessor 中按 `cv::IMREAD_UNCHANGED`（校验通道数与 dtype）读取高度图/深度图，并结合各自物理尺度与归一化策略生成模型输入 Tensor，与现有 2D 任务管线互不耦合。
4. **点云渲染与 VTK 运行时部署**：
   - [CMakeLists.txt](../CMakeLists.txt#L25-L44) 中已存在可选的 `VTK_DIR` 探测逻辑（包含 `CommonCore`、`CommonDataModel`、`InteractionStyle`、`RenderingCore`、`RenderingOpenGL2`、`RenderingQt`、`GUISupportQt`）及 `VTK_RUNTIME_DIR` DLL 复制逻辑。
   - 正式启用 3D 点云视口时，再把 VTK 从“可选运行时提示”升级为明确的 3D 模块链接与白名单部署项，并与当前 2D 画布的 `QWidget` 视口隔离，避免影响纯 2D 任务页面和已有测试的初始化开销。
