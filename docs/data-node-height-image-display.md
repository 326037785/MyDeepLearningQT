# Data 节点 TIFF 高度图显示规则

本规则记录 Core 与 Qt 的 TIFF 高度图显示约定。首期开发与验收范围是 Data 节点的高度图预览。深度图、点云、Task 标注、训练和推理另行设计。

## 输入约定

高度图预览只接收 `.tif` 和 `.tiff`，并保留解码后的原始数值精度。输入方保证文件属于以下两种格式，预览直接按通道数处理。

- 单通道 TIFF 的像素值就是高度。
- 规整 MVTec XYZ TIFF 的三个分量按输入约定为 X、Y、Z。仅在预览时提取文件中的第三个分量 Z。用实际样本核对后，当前 Core 的 OpenCV 解码结果中 Z 位于索引 `0`。

其他图像格式和通道布局超出高度图预览的支持范围。预览处理保留原始 TIFF 和原始像素尺寸。

## Core 高度归一化

在 Core 的 `common/processor` 提供 `NormalizedHeightImage`。输入为单通道高度数据，按以下顺序得到 `[0, 1]` 的归一化高度。

1. 剔除非有限值，以及落在闭区间 `[invalid_low, invalid_high]` 外的像素。`invalid_low` 默认为 `-100`，`invalid_high` 默认为 `100`。两个参数使用原始高度单位。
2. `remove_outlier` 默认为 `false`。启用时，用第一步保留的像素计算均值和标准差，做一次 `均值 ± 6σ` 筛选。
3. 用剩余有效像素的最小值与最大值做逐图线性归一化。有有效高差时，最低点对应 `0`，最高点对应 `1`。保留像素有效性，供显示阶段区分被剔除的像素和有效最低点。

## Core 伪彩色与 Qt 交互

在 Core 的 `common/processor` 提供伪彩色接口，输入为归一化高度，另接收 `display_low`、`display_high` 两个色带位置，取值满足 `0 ≤ display_low ≤ display_high ≤ 1`，默认分别为 `0` 和 `1`。对每个有效像素按以下关系取色。

```text
色带位置 = display_low + 归一化高度 × (display_high − display_low)
```

默认用满色带。把任一端向内移动会压缩整幅高度图使用的色带范围。所有有效像素仍然显示。

Data 节点默认以灰度预览两类 TIFF。用户点击图标开启伪彩色，鼠标悬停时提示「伪彩色」。开启后显示一条双把手滑条，两个把手分别给出 `display_low` 和 `display_high`。拖动时复用当前归一化结果，实时重做颜色映射。

Data 节点调用 `NormalizedHeightImage` 时使用 `-100`、`100` 和 `false`。这三个参数属于开发者设置。高度图预览的用户调节项只有伪彩色开关与色带滑条。

## Data 节点验收

Core 和 Qt 各自的 `test/testdata/height` 保留同一对可迁移的测试样本。Core 的 `height_image_contract` 验证解码、Z 通道、归一化和映射数值，Qt 的 `height_dataset_visual_contract` 验证导入和界面交互。

- `synthetic_laser_single_channel_height.tif` 是独立生成的 `800 × 6459` 单通道浮点高度图，包含边界值 `-100`。实际激光样本 `laser_camera_single_channel_height.tif` 仅保留在本地，供手动复验。
- `mvtec_cable_gland_xyz_height.tiff` 是 MVTec `cable_gland/train/good/xyz/000.tiff` 的原样副本，尺寸为 `400 × 400`。来源和许可证见[测试样本说明](../test/testdata/height/README.md)。

- 用单通道 TIFF 验证默认灰度、伪彩色开关及悬停提示，并确认区间外与非有限值不参与有效高度统计。
- 用 X、Y、Z 数值可区分的规整 MVTec XYZ TIFF，确认灰度和伪彩色均来自 Z 分量，且使用同一套显示流程。
- 验证滑条默认使用完整色带。缩小色带范围时，原先最低和最高的有效像素分别使用两个把手指定的颜色，所有有效像素仍显示，原始数据不变。
- 确认 Qt 界面没有原始高度阈值或 6σ 设置项。
