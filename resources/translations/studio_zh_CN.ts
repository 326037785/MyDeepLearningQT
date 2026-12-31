<?xml version='1.0' encoding='utf-8'?>
<TS version="2.1" language="zh_CN" sourcelanguage="en">
  <context>
    <name>QObject</name>
    <message><source>Assigned %1 sample(s) to %2.</source><translation>已将 %1 个样本划分至 %2。</translation></message>
    <message><source>Image AUROC</source><translation>图像级 AUROC</translation></message>
    <message><source>Anomaly maps and masks</source><translation>异常分数图与二值图</translation></message>
    <message><source>Not annotated</source><translation>未标注</translation></message>
    <message><source>Target: %1</source><translation>标注：%1</translation></message>
    <message><source>Target</source><translation>标注</translation></message>
    <message><source>Prediction</source><translation>预测</translation></message>
    <message><source>Score</source><translation>分数</translation></message>
    <message><source>Threshold</source><translation>阈值</translation></message>
    <message><source>Recommended</source><translation>推荐阈值</translation></message>
    <message><source>Annotations</source><translation>标注</translation></message>
    <message><source>Heatmap</source><translation>热力图</translation></message>
    <message><source>Choose a class, then assign it to the selected images.</source><translation>选择类别后，为选中的图像赋类。</translation></message>
    <message><source>Assign to selected images</source><translation>应用到选中图像</translation></message>
    <message><source>Classes</source><translation>类别</translation></message>
    <message>
        <source>No enabled split accepts sample %1. Enable Test or change the sample scope.</source>
        <translation>样本 %1 无法分配到已启用的集合。请将测试集比例设为正数或调整样本范围。</translation>
    </message>
    <message>
        <source>Unsupported sample task.</source>
        <translation>不支持该任务的样本划分。</translation>
    </message>
    <message>
        <source>Cannot apply split</source>
        <translation>无法应用划分</translation>
    </message>
    <message>
        <source>Unsupported results task: %1</source>
        <translation>不支持该任务的结果展示：%1</translation>
    </message>
    <message>
        <source>Unsupported inference task: %1</source>
        <translation>不支持该推理任务：%1</translation>
    </message>
    <message>
        <source>Choose a .json, .yaml or .yml file.</source>
        <translation>请选择 .json、.yaml 或 .yml 文件。</translation>
    </message>
    <message>
        <source>Expected a YAML mapping.</source>
        <translation>此处需要 YAML 键值对。</translation>
    </message>
    <message>
        <source>Duplicate field: %1</source>
        <translation>字段 %1 重复。</translation>
    </message>
    <message>
        <source>Expected an image path.</source>
        <translation>此处需要图片路径。</translation>
    </message>
    <message>
        <source>Invalid value for %1.</source>
        <translation>字段 %1 的值无效。</translation>
    </message>
    <message>
        <source>JSON error at byte %1: %2</source>
        <translation>JSON 在第 %1 字节处出错，%2</translation>
    </message>
    <message>
        <source>Expected one document containing only the samples array.</source>
        <translation>文件须为单个文档，顶层仅包含 samples 数组。</translation>
    </message>
    <message>
        <source>Sample %1 requires sample_id, image_paths and split.</source>
        <translation>第 %1 条记录须包含 sample_id、image_paths 和 split。</translation>
    </message>
    <message>
        <source>Invalid image path for %1.</source>
        <translation>样本 %1 的图片路径无效。</translation>
    </message>
    <message>
        <source>There are no samples to export.</source>
        <translation>没有可导出的样本。</translation>
    </message>
    <message>
        <source>The split file contains no samples.</source>
        <translation>划分文件不包含样本。</translation>
    </message>
    <message>
        <source>Repeated sample ID: %1</source>
        <translation>样本 ID 重复，%1。</translation>
    </message>
    <message>
        <source>Sample %1 is missing. Use exclude to omit it.</source>
        <translation>缺少样本 %1。如需排除，请将 split 填为 exclude。</translation>
    </message>
    <message>
        <source>Image paths or their order changed for sample %1.</source>
        <translation>样本 %1 的图片路径或顺序与当前任务不一致。</translation>
    </message>
    <message>
        <source>Sample %1 requires train, val, test or exclude.</source>
        <translation>样本 %1 的 split 须填为 train、val、test 或 exclude。</translation>
    </message>
    <message>
        <source>Sample %1 (%2) is not annotated. AD training and validation require confirmed OK samples.</source>
        <translation>样本 %1（%2）尚未标注。异常检测的训练集和验证集只能使用已确认的 OK 样本。</translation>
    </message>
    <message>
        <source>AD train and val require OK samples. Check %1 (%2).</source>
        <translation>异常检测训练集和验证集仅接受 OK 样本，请检查 %1（%2）。</translation>
    </message>
    <message>
        <source>Unknown sample ID: %1</source>
        <translation>找不到样本 ID %1。</translation>
    </message>
    <message>
        <source>The split excludes every sample.</source>
        <translation>划分文件排除了所有样本。</translation>
    </message>
    <message><source>Repair mode</source><translation>修补模式</translation></message>
    <message><source>Light</source><translation>轻度</translation></message>
    <message><source>Medium</source><translation>中度</translation></message>
    <message><source>Strong</source><translation>强</translation></message>
    <message><source>%1 detection(s)&#10;Confidence threshold: %2&#10;NMS IoU: %3&#10;Max detections: %4</source><translation>%1 个检测框&#10;置信度阈值：%2&#10;NMS IoU：%3&#10;最多检测框数：%4</translation></message>
    <message><source>%1 detection(s)&#10;Confidence threshold: %2&#10;Max detections: %3</source><translation>%1 个检测框&#10;置信度阈值：%2&#10;最多检测框数：%3</translation></message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="28" />
      <source>Please enter a project name.</source>
      <translation>请输入项目名称。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="32" />
      <source>The project name contains characters that are not valid in a Windows directory name.</source>
      <translation>项目名称包含 Windows 文件夹名称中不允许使用的字符。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="39" />
      <source>The project name is reserved by Windows.</source>
      <translation>项目名称是 Windows 保留名称。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="54" />
      <source>Please select a project parent directory.</source>
      <translation>请选择项目的父目录。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="59" />
      <source>The project parent path is not a directory.</source>
      <translation>项目父路径不是文件夹。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="65" />
      <source>The project parent directory is not writable.</source>
      <translation>项目父目录不可写。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="71" />
      <source>The project path escapes the selected parent directory.</source>
      <translation>项目路径超出了选定的父目录。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="76" />
      <source>Choose a location other than the current project directory.</source>
      <translation>请选择当前项目目录以外的位置。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="77" />
      <source>A project copy cannot be created inside its source project.</source>
      <translation>不能在源项目内部创建项目副本。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="84" />
      <source>The target path is not a directory.</source>
      <translation>目标路径不是文件夹。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/application/project_path_validator.cpp" line="89" />
      <source>The target directory already exists and is not empty.</source>
      <translation>目标文件夹已存在且不为空。</translation>
    </message>
    <message><source>Class</source><translation>类别</translation></message>
    <message><source>Class %1</source><translation>类别 %1</translation></message>
    <message><source>Area</source><translation>面积</translation></message>
    <message><source>Confidence</source><translation>置信度</translation></message>
    <message><source>Unknown</source><translation>未知</translation></message>
    <message><source>%1 px</source><translation>%1 像素</translation></message>
  </context>
  <context>
    <name>studio::MainWindow</name>
    <message>
      <location filename="../../src/app/main_window.cpp" line="79" />
      <source>Project commands</source>
      <translation>项目操作</translation>
    </message>
    <message>
      <location filename="../../src/app/main_window.cpp" line="83" />
      <source>File</source>
      <translation>文件</translation>
    </message>
    <message>
      <source>Edit</source>
      <translation>编辑</translation>
    </message>
    <message>
      <location filename="../../src/app/main_window.cpp" line="85" />
      <source>View</source>
      <translation>视图</translation>
    </message>
    <message>
      <location filename="../../src/app/main_window.cpp" line="86" />
      <source>Settings</source>
      <translation>设置</translation>
    </message>
    <message>
      <location filename="../../src/app/main_window.cpp" line="91" />
      <location filename="../../src/app/main_window.cpp" line="138" />
      <source>Ready</source>
      <translation>就绪</translation>
    </message>
  </context>
  <context>
    <name>studio::ActivityLog</name>
    <message>
      <source>Activity Log...</source>
      <translation>活动日志…</translation>
    </message>
    <message>
      <source>Activity Log</source>
      <translation>活动日志</translation>
    </message>
    <message>
      <source>Log file</source>
      <translation>日志文件</translation>
    </message>
    <message>
      <source>Training log %1</source>
      <translation>训练日志 %1</translation>
    </message>
    <message>
      <source>Log unavailable</source>
      <translation>无法打开日志</translation>
    </message>
    <message>
      <source>Cannot open log file:
%1

%2</source>
      <translation>无法打开日志文件：
%1

%2</translation>
    </message>
  </context>
  <context>
    <name>studio::NewProjectDialog</name>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="20" />
      <source>New Project</source>
      <translation>新建项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="24" />
      <source>Create a new project</source>
      <translation>创建新项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="29" />
      <source>Choose a name and parent location. The project directory and project.json will be created immediately.</source>
      <translation>选择项目名称和父目录，项目文件夹与 project.json 将立即创建。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="40" />
      <source>My Deep Learning Project</source>
      <translation>我的深度学习项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="41" />
      <source>Name</source>
      <translation>名称</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="57" />
      <source>Browse for project directory</source>
      <translation>选择项目目录</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="60" />
      <source>Location</source>
      <translation>位置</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="64" />
      <source>Optional project description</source>
      <translation>项目描述（可选）</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="65" />
      <source>Description</source>
      <translation>描述</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="73" />
      <source>Create</source>
      <translation>创建</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="100" />
      <source>Select project location</source>
      <translation>选择项目位置</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="108" />
      <source>Invalid name</source>
      <translation>名称无效</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="116" />
      <source>Invalid location</source>
      <translation>位置无效</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="126" />
      <source>Create failed</source>
      <translation>创建失败</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/new_project_dialog.cpp" line="127" />
      <source>Unable to create the project directory.</source>
      <translation>无法创建项目文件夹。</translation>
    </message>
  </context>
  <context>
    <name>studio::ProjectHome</name>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="37" />
      <source>Vision workflow</source>
      <translation>视觉工作流</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="135" />
      <source>Build a %1</source>
      <translation>创建%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="135" />
      <source>Vision Project</source>
      <translation>视觉项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="150" />
      <source>New Project</source>
      <translation>新建项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="150" />
      <source>Start a new workspace</source>
      <translation>开始新的工作区</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="153" />
      <source>Open Project</source>
      <translation>打开项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="153" />
      <source>Choose a project file</source>
      <translation>选择项目文件</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="155" />
      <source>Recent Projects</source>
      <translation>最近项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="155" />
      <source>Browse recent projects</source>
      <translation>查看最近打开的项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="167" />
      <source>Recent projects</source>
      <translation>最近项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="173" />
      <source>Project</source>
      <translation>项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="173" />
      <source>Path</source>
      <translation>路径</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="173" />
      <source>Last modified</source>
      <translation>上次修改</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="173" />
      <source>Actions</source>
      <translation>操作</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="183" />
      <source>No recent projects</source>
      <translation>暂无最近项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="230" />
      <source>Untitled project</source>
      <translation>未命名项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="249" />
      <source>Open</source>
      <translation>打开</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="253" />
      <source>More actions</source>
      <translation>更多操作</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_home.cpp" line="256" />
      <source>Delete project</source>
      <translation>删除项目</translation>
    </message>
    <message>
      <source>Semantic Segmentation</source>
      <translation>语义分割</translation>
    </message>
    <message>
      <source>Classification</source>
      <translation>分类</translation>
    </message>
    <message>
      <source>Object Detection</source>
      <translation>目标检测</translation>
    </message>
  </context>
  <context>
    <name>studio::ProjectModelBrowser</name>
    <message><source>Models</source><translation>模型</translation></message>
    <message><source>Convert model…</source><translation>转换模型…</translation></message>
    <message><source>Export selection…</source><translation>导出所选项…</translation></message>
    <message><source>Delete selection…</source><translation>删除所选项…</translation></message>
    <message><source>This model has no LibTorch weights.</source><translation>当前模型无 LibTorch 权重。</translation></message>
    <message><source>%1 models</source><translation>%1 个模型</translation></message>
    <message><source>%1 models selected</source><translation>已选 %1 个模型</translation></message>
    <message><source>%1 weights selected</source><translation>已选 %1 个权重</translation></message>
    <message><source>Rename model…</source><translation>重命名模型…</translation></message>
</context>
<context>
    <name>studio::ModelActions</name>
    <message><source>Rename model</source><translation>重命名模型</translation></message>
    <message><source>Model name</source><translation>模型名称</translation></message>
    <message><source>Model name cannot be empty.</source><translation>模型名称不能为空。</translation></message>
    <message><source>Cannot rename model</source><translation>无法重命名模型</translation></message>
    <message><source>Deleting models…</source><translation>正在删除模型…</translation></message>
    <message><source>Deleting weights…</source><translation>正在删除权重…</translation></message>
    <message><source>Clearing models…</source><translation>正在清空模型列表…</translation></message>
</context>
<context>
    <name>studio::ProjectModule</name>
    <message><source>Close DeepLearning Studio?</source><translation>确定关闭 DeepLearning Studio 吗？</translation></message>
    <message><source>Saving project…</source><translation>正在保存项目…</translation></message>
    <message><source>Loading project…</source><translation>正在加载项目…</translation></message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="45" />
      <source>Home</source>
      <translation>首页</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="48" />
      <source>New Project</source>
      <translation>新建项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="51" />
      <source>Open Project</source>
      <translation>打开项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="54" />
      <source>Save</source>
      <translation>保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="59" />
      <source>Recent Projects</source>
      <translation>最近项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="60" />
      <source>New from Template</source>
      <translation>从模板新建</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="61" />
      <source>Semantic segmentation</source>
      <translation>语义分割</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="62" />
      <source>Image classification</source>
      <translation>图像分类</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="67" />
      <source>Save As...</source>
      <translation>另存为...</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="75" />
      <source>Project Properties...</source>
      <translation>项目属性...</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="79" />
      <source>Close Project</source>
      <translation>关闭项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="83" />
      <source>Exit</source>
      <translation>退出</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="91" />
      <source>Project metadata</source>
      <translation>项目信息</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="101" />
      <source>Name</source>
      <translation>名称</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="102" />
      <source>Description</source>
      <translation>描述</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="103" />
      <source>Location</source>
      <translation>位置</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="112" />
      <source>Invalid project name</source>
      <translation>项目名称无效</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="117" />
      <source>Project</source>
      <translation>项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="131" />
      <source>Not saved</source>
      <translation>未保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="137" />
      <source>Unsaved changes  *</source>
      <translation>未保存的更改  *</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="138" />
      <source>Saved</source>
      <translation>已保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="138" />
      <source>Saved: Never</source>
      <translation>尚未保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="158" />
      <source>Task running</source>
      <translation>任务正在运行</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="159" />
      <source>Wait for the current operation to finish before closing.</source>
      <translation>请等待当前操作结束后再关闭。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="181" />
      <source>Unsaved project</source>
      <translation>项目尚未保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="181" />
      <source>Save changes to %1 before continuing?</source>
      <translation>继续之前是否保存对 %1 的更改？</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="195" />
      <source>Project saved: %1</source>
      <translation>项目已保存：%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="196" />
      <source>Project saved</source>
      <translation>项目已保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="199" />
      <source>Save failed</source>
      <translation>保存失败</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="211" />
      <source>Shared external resources</source>
      <translation>共享的外部资源</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="212" />
      <source>This project contains %1 external resource reference(s). They will remain shared and will not be copied.</source>
      <translation>此项目包含 %1 个外部资源引用。它们将继续共享，不会被复制。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="221" />
      <source>Project copy created: %1</source>
      <translation>已创建项目副本：%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="222" />
      <source>Project saved as an independent copy</source>
      <translation>项目已保存为独立副本</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="225" />
      <source>Save Project As failed</source>
      <translation>项目另存为失败</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="258" />
      <source>Project created: %1</source>
      <translation>项目已创建：%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="259" />
      <source>Project created</source>
      <translation>项目已创建</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="259" />
      <source>Project created from template</source>
      <translation>已从模板创建项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="262" />
      <source>Create project failed</source>
      <translation>创建项目失败</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="269" />
      <source>Open project</source>
      <translation>打开项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="269" />
      <source>DeepLearning Project (project.json)</source>
      <translation>DeepLearning 项目 (project.json)</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="277" />
      <source>Project opened: %1</source>
      <translation>项目已打开：%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="278" />
      <source>Project opened - add nodes from Node Library or double-click an existing node to configure it.</source>
      <translation>项目已打开，可从节点库添加节点或双击现有节点进行配置。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="281" />
      <source>Open rejected</source>
      <translation>无法打开项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="292" />
      <location filename="../../src/modules/project/ui/project_module.cpp" line="299" />
      <location filename="../../src/modules/project/ui/project_module.cpp" line="310" />
      <source>Cannot delete project</source>
      <translation>无法删除项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="292" />
      <source>Project file is missing:
%1</source>
      <translation>项目文件不存在：
%1</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="299" />
      <source>Refusing to delete a filesystem root.</source>
      <translation>不能删除文件系统根目录。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="303" />
      <source>Delete project</source>
      <translation>删除项目</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="304" />
      <source>Permanently delete this Project and all files under:

%1

This cannot be recovered.</source>
      <translation>永久删除该项目及以下目录中的所有文件：

%1

此操作无法撤销。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/project_module.cpp" line="310" />
      <source>Cannot delete Project directory:
%1</source>
      <translation>无法删除项目文件夹：
%1</translation>
    </message>
    <message><source>Workflow %1 / TaskNode %2</source><translation>工作流 %1 / 任务节点 %2</translation></message>
    <message><source>%1: model_list.json is missing; the ModelList is empty.</source><translation>%1：model_list.json 已丢失，模型清单为空。</translation></message>
    <message><source>%1 / model %2: missing weights %3%4</source><translation>%1 / 模型 %2：权重 %3 已丢失%4</translation></message>
    <message><source> (all model weights are missing)</source><translation>（模型的全部权重均已丢失）</translation></message>
    <message><source>Missing model assets</source><translation>模型资产缺失</translation></message>
    <message><source>Model assets no longer exist. Existing inference results depend on these models.

Clean up the missing weights and their inference results? Models whose weights are all missing will be deleted. A missing ModelList will remain empty and its orphaned inference results will be cleared.

Cancel keeps Project data unchanged; unavailable weights cannot be used for training or inference.</source><translation>模型资产已经不存在，现有推理结果依赖这些模型。

是否清理缺失的权重及对应推理结果？全部权重缺失的模型将被删除。模型清单缺失时保持为空，并清理该任务节点下失去模型引用的推理结果。

取消将保持项目数据不变；缺失的权重不可用于训练或推理。</translation></message>
    <message><source>Cannot clean up model assets</source><translation>无法清理模型资产</translation></message>
  </context>
  <context>
    <name>studio::SaveProjectAsDialog</name>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="25" />
      <source>Save Project As</source>
      <translation>项目另存为</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="29" />
      <source>Create an independent copy. Project resources stored inside the current project are copied; external resources remain shared.</source>
      <translation>创建独立副本。当前项目内部的资源将被复制，外部资源仍保持共享。</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="34" />
      <source> Copy</source>
      <translation> 副本</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="36" />
      <source>Project name</source>
      <translation>项目名称</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="48" />
      <source>Browse...</source>
      <translation>浏览...</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="52" />
      <source>Location</source>
      <translation>位置</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="58" />
      <source>Final path</source>
      <translation>目标路径</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="88" />
      <source>Select project parent directory</source>
      <translation>选择项目父目录</translation>
    </message>
    <message>
      <location filename="../../src/modules/project/ui/dialogs/save_project_as_dialog.cpp" line="97" />
      <source>Ready to create the project copy.</source>
      <translation>可以创建项目副本。</translation>
    </message>
  </context>
  <context>
    <name>studio::SettingsModule</name>
    <message>
      <source>Auto-save annotations</source>
      <translation>标注自动保存</translation>
    </message>
    <message>
      <source>Save the current annotation when switching samples.</source>
      <translation>切换样本时保存当前标注。</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="21" />
      <source>Preferences...</source>
      <translation>首选项...</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="38" />
      <source>Settings</source>
      <translation>设置</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="51" />
      <source>Language saved</source>
      <translation>语言设置已保存</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="52" />
      <source>Restart the application to apply the language change.</source>
      <translation>请重启应用以应用语言设置。</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="58" />
      <source>Preferences</source>
      <translation>首选项</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="66" />
      <source>Language</source>
      <translation>语言</translation>
    </message>
    <message>
      <location filename="../../src/modules/settings/ui/settings_module.cpp" line="68" />
      <source>Language changes take effect after restarting the application.</source>
      <translation>语言更改将在重启应用后生效。</translation>
    </message>
  </context>
  <context>
    <name>studio::WorkflowModule</name>
    <message>
      <location filename="../../src/modules/workflow/ui/workflow_module.cpp" line="434" />
      <source>Node Library</source>
      <translation>节点库</translation>
    </message>
    <message>
      <location filename="../../src/modules/workflow/ui/workflow_module.cpp" line="492" />
      <source>Properties</source>
      <translation>属性</translation>
    </message>
    <message>
      <location filename="../../src/modules/workflow/ui/workflow_module.cpp" line="851" />
      <source>Ready</source>
      <translation>就绪</translation>
    </message>
    <message><source>Data</source><translation>数据</translation></message>
    <message><source>Dataset</source><translation>数据集</translation></message>
    <message><source>Task</source><translation>任务</translation></message>
    <message><source>Semantic Segmentation</source><translation>语义分割</translation></message>
    <message><source>Classification</source><translation>分类</translation></message>
    <message><source>Object Detection</source><translation>目标检测</translation></message>
    <message><source>Add workflow</source><translation>添加工作流</translation></message>
    <message><source>Close workflow</source><translation>关闭工作流</translation></message>
    <message><source>Clear workflow</source><translation>清空工作流</translation></message>
    <message><source>Delete</source><translation>删除</translation></message>
    <message><source>Open Task</source><translation>打开任务</translation></message>
    <message><source>Load Example Workflow</source><translation>加载示例工作流</translation></message>
    <message><source>Minimap</source><translation>缩略图</translation></message>
    <message><source>Drag to move around the workflow.</source><translation>拖动以移动工作流画布。</translation></message>
    <message><source>Show the workflow grid and snap moved nodes to it.</source><translation>显示网格并将移动的节点吸附到网格。</translation></message>
    <message><source>Align or distribute the selected workflow nodes.</source><translation>对齐或分布选中的节点。</translation></message>
    <message><source>Fit the complete workflow into view</source><translation>显示完整工作流</translation></message>
    <message><source>Needs review: %1</source><translation>需要检查：%1</translation></message>
    <message><source>Node %1: </source><translation>节点 %1：</translation></message>
    <message><source>%1 valid image(s)</source><translation>%1 张有效图像</translation></message>
    <message><source>No images imported</source><translation>尚未导入图像</translation></message>
    <message><source>Task and model not configured</source><translation>尚未配置任务和模型</translation></message>
    <message><source>Model %1</source><translation>模型 %1</translation></message>
    <message><source>Running</source><translation>运行中</translation></message>
    <message><source>Success</source><translation>成功</translation></message>
    <message><source>Error</source><translation>错误</translation></message>
    <message><source>Not ready</source><translation>未就绪</translation></message>
  </context>
  <context>
    <name>studio::WeightConversionPopup</name>
    <message><source>Convert weight</source><translation>转换权重</translation></message>
    <message><source>Convert</source><translation>转换</translation></message>
    <message><source>CPU / FP32</source><translation>CPU / FP32</translation></message>
    <message><source>Conversion is not available for this model or format.</source><translation>当前模型或格式暂不支持转换。</translation></message>
  </context>
  <context>
    <name>studio::ExecutionModule</name>
    <message><source>Converting weight to %1…</source><translation>正在将权重转换为 %1…</translation></message>
    <message><source>Converting %1 to %2</source><translation>正在将 %1 转换为 %2</translation></message>
    <message><source>Cannot convert weight</source><translation>无法转换权重</translation></message>
    <message><source>The weight was converted but the project could not be saved: %1</source><translation>权重已转换，但无法保存项目：%1</translation></message>
    <message><source>&#10;Could not remove the incomplete asset: %1</source><translation>&#10;无法删除未完成的资产：%1</translation></message>
    <message><source>Weight converted to %1</source><translation>权重已转换为 %1</translation></message>
    <message><source>Weight conversion failed: %1</source><translation>权重转换失败：%1</translation></message>
    <message><source>Weight conversion</source><translation>权重转换</translation></message>
    <message><source>Error</source><translation>错误</translation></message>
  </context>
  <context>
    <name>QWidget</name>
    <message><source>Annotations</source><translation>标注</translation></message>
    <message><source>Heatmap</source><translation>热力图</translation></message>
    <message><source>Prediction</source><translation>预测</translation></message>
    <message><source>Image score</source><translation>图像评分</translation></message>
    <message><source>NG threshold</source><translation>NG 阈值</translation></message>
    <message><source>Max</source><translation>最大值</translation></message>
    <message><source>Top 1% mean</source><translation>前 1% 均值</translation></message>
    <message><source>Integral</source><translation>积分</translation></message>
    <message>
        <source>Export split template</source>
        <translation>导出划分模板</translation>
    </message>
    <message>
        <source>Export current split</source>
        <translation>导出当前划分</translation>
    </message>
    <message>
        <source>Exported %1 samples to %2</source>
        <translation>已将 %1 个样本导出到 %2</translation>
    </message>
    <message>
        <source>Train  %1     Val  %2     Test  %3     Excluded  %4</source>
        <translation>训练集  %1     验证集  %2     测试集  %3     排除  %4</translation>
    </message>
    <message>
        <source>Replace the split for all samples in this task?</source>
        <translation>替换当前任务全部样本的划分和选择状态？</translation>
    </message>
    <message>
        <source>Training may derive validation samples from Train.</source>
        <translation>未指定验证集，训练时可能从训练集派生验证样本。</translation>
    </message>
    <message>
        <source>Apply</source>
        <translation>应用</translation>
    </message>
    <message>
        <source>Cannot import split</source>
        <translation>无法导入划分</translation>
    </message>
    <message>
        <source>Imported split from %1</source>
        <translation>已从 %1 导入划分</translation>
    </message>
    <message>
        <source>Select all visible samples</source>
        <translation>全选可见样本</translation>
    </message>
    <message>
        <source>Import split</source>
        <translation>导入划分</translation>
    </message>
    <message>
        <source>Export split</source>
        <translation>导出划分</translation>
    </message>
    <message>
        <source>Template</source>
        <translation>模板</translation>
    </message>
    <message>
        <source>Current split</source>
        <translation>当前划分</translation>
    </message>
    <message>
        <source>Smart Split</source>
        <translation>智能划分</translation>
    </message>
    <message>
        <source>Filter</source>
        <translation>筛选</translation>
    </message>
    <message>
        <source>Filter (active)</source>
        <translation>筛选中</translation>
    </message>
    <message>
        <source>Filter samples by split and class</source>
        <translation>按划分和类别筛选样本</translation>
    </message>
    <message>
        <source>Set split ratios and seed for visible samples</source>
        <translation>设置可见样本的划分比例和随机种子</translation>
    </message>
    <message><source>Inference failed. See Activity Log for details.</source><translation>推理失败。详情请查看活动日志。</translation></message>
    <message><source>Square training image size</source><translation>训练图像尺寸</translation></message>
    <message><source>TP / FP / FN</source><translation>TP / FP / FN</translation></message>
    <message><source>Top confidence</source><translation>最高置信度</translation></message>
    <message><source>%1 detection(s)</source><translation>%1 个检测框</translation></message>
    <message><source> · False positives per negative image: %1</source><translation> · 每张负样本误检数：%1</translation></message>
  </context>
  <context>
    <name>studio::DetectionAnnotationWidget</name>
    <message><source>Results</source><translation>结果</translation></message>
    <message><source>No inference result for this image.</source><translation>此图像暂无推理结果。</translation></message>
    <message><source>Annotated</source><translation>已标注</translation></message>
    <message><source>Unannotated</source><translation>未标注</translation></message>
    <message><source>Samples</source><translation>样本</translation></message>
    <message><source>SAMPLES</source><translation>样本</translation></message>
    <message><source>Inspector</source><translation>检查器</translation></message>
    <message><source>Annotation</source><translation>标注</translation></message>
    <message><source>Inference</source><translation>推理</translation></message>
    <message><source>Classes</source><translation>类别</translation></message>
    <message><source>Annotation classes</source><translation>标注类别</translation></message>
    <message><source>Select box</source><translation>选择标注框</translation></message>
    <message><source>Draw box (R)</source><translation>绘制标注框（R）</translation></message>
    <message><source>Delete selected box (Del)</source><translation>删除所选标注框（Del）</translation></message>
    <message><source>Undo</source><translation>撤销</translation></message>
    <message><source>Redo</source><translation>重做</translation></message>
    <message><source>Show annotations</source><translation>显示标注</translation></message>
    <message><source>Show predictions</source><translation>显示预测</translation></message>
    <message><source>Zoom out</source><translation>缩小</translation></message>
    <message><source>Zoom in</source><translation>放大</translation></message>
    <message><source>Fit image</source><translation>适应画布</translation></message>
    <message><source>Previous sample</source><translation>上一个样本</translation></message>
    <message><source>Next sample</source><translation>下一个样本</translation></message>
    <message><source>Save annotations</source><translation>保存标注</translation></message>
    <message><source>Add class</source><translation>添加类别</translation></message>
    <message><source>Rename class</source><translation>重命名类别</translation></message>
    <message><source>Delete class</source><translation>删除类别</translation></message>
    <message><source>Class name</source><translation>类别名称</translation></message>
    <message><source>Cannot edit class</source><translation>无法编辑类别</translation></message>
    <message><source>Delete “%1” and its boxes from all samples?</source><translation>删除类别“%1”及所有样本中的该类标注框？</translation></message>
    <message><source>Mark as reviewed with no objects</source><translation>确认此图没有目标</translation></message>
    <message><source>Select a sample</source><translation>请选择样本</translation></message>
    <message><source>Cannot read image</source><translation>无法读取图像</translation></message>
    <message><source>OD requires one image per sample</source><translation>目标检测要求每个样本只有一张图像</translation></message>
    <message><source>Cannot save boxes</source><translation>无法保存标注框</translation></message>
    <message><source>Unsaved boxes</source><translation>未保存的标注框</translation></message>
    <message><source>Save the current boxes before continuing?</source><translation>继续之前保存当前的标注框？</translation></message>
  </context>
  <context>
    <name>DatasetImportDialog</name>
    <message><source>Pseudocolor</source><translation>伪彩色</translation></message>
    <message><source>Pseudocolor range</source><translation>伪彩色范围</translation></message>
  </context>
  <context>
    <name>QFrame</name>
    <message><source>Assign class</source><translation>设置类别</translation></message>
    <message><source>Clear annotation</source><translation>清除标注</translation></message>
    <message><source>CLASSES</source><translation>类别</translation></message>
  </context>
  <context>
    <name>QSplitter</name>
    <message><source>Annotations</source><translation>标注</translation></message>
    <message><source>Heatmap</source><translation>热力图</translation></message>
    <message><source>Prediction</source><translation>预测</translation></message>
  </context>
<context>
    <name>studio::ModelDetails</name>
    <message><source>Keep on top</source><translation>窗口置顶</translation></message>
    <message><source>Stop keeping on top</source><translation>取消置顶</translation></message>
    <message><source>Close</source><translation>关闭</translation></message>
    <message><source>Model details</source><translation>模型详情</translation></message>
    <message><source>Overview</source><translation>概览</translation></message>
    <message><source>Evaluation</source><translation>评估</translation></message>
    <message><source>Weights</source><translation>权重</translation></message>
    <message><source>Model configuration</source><translation>模型配置</translation></message>
    <message><source>Task</source><translation>任务</translation></message>
    <message><source>Network</source><translation>网络</translation></message>
    <message><source>Capacity</source><translation>规模</translation></message>
    <message><source>Input size</source><translation>输入尺寸</translation></message>
    <message><source>Classes</source><translation>类别数</translation></message>
    <message><source>Weight precision</source><translation>权重精度</translation></message>
    <message><source>Validation</source><translation>验证集</translation></message>
    <message><source>%1 classes</source><translation>%1个类别</translation></message>
    <message><source>Mean IoU</source><translation>平均交并比</translation></message>
    <message><source>Pixel accuracy</source><translation>像素准确率</translation></message>
    <message><source>Accuracy</source><translation>准确率</translation></message>
    <message><source>F1 score</source><translation>F1分数</translation></message>
    <message><source>IoU by class</source><translation>各类别IoU</translation></message>
    <message><source>F1 by class</source><translation>各类别F1</translation></message>
    <message><source>Precision</source><translation>精确率</translation></message>
    <message><source>Recall</source><translation>召回率</translation></message>
    <message><source>Runtime artifacts</source><translation>运行时权重</translation></message>
    <message><source>Missing file</source><translation>文件缺失</translation></message>
    <message><source>Weight variants</source><translation>权重版本</translation></message>
    <message><source>Created %1</source><translation>创建于%1</translation></message>
    <message><source>Semantic Segmentation</source><translation>语义分割</translation></message>
    <message><source>Object Detection</source><translation>目标检测</translation></message>
    <message><source>Classification</source><translation>图像分类</translation></message>
    <message><source>Anomaly Detection</source><translation>异常检测</translation></message>
    <message><source>No evaluation results for this weight.</source><translation>当前权重暂无评估结果。</translation></message>
    <message><source>Confusion matrix · % by actual class</source><translation>混淆矩阵（按真实类别归一化，%）</translation></message>
    <message><source>Actual %1 · Predicted %2 · %3</source><translation>真实%1，预测%2，计数%3</translation></message>
    <message><source>%1 / 4 available</source><translation>%1/4可用</translation></message>
</context>
</TS>
