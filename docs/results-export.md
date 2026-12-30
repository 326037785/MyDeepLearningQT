# Results export

Results > Export delivers analysis tables and optional prediction artifacts for the current TaskNode and Model/Weight branch. Open Folder continues to open the internal inference directory. Project persistence and Model Export retain their existing responsibilities.

For [AD](ad-inference.md), exporting predictions includes the floating-point TIFF in `maps/` and a binary PNG in `masks/`. Each image entry in `meta/inference.json` references both files. Visualization export includes the heatmap.

## Scope

The default scope is **Current filtered results**: every row matching the Results Sample Filter and Metric Filter, in the current table order. The highlighted table row does not restrict export. **All results for this Model/Weight** bypasses these filters within the same branch. Empty scopes cannot be exported.

CSV rows, prediction artifacts and summary metrics use one image set. Export summary metrics do not apply the separate Performance Scope selector or exclude table rows based on their dataset selection flag. They are recomputed through `TaskWorkspaceService::metrics` and Core accumulators over the exported set. Split follows Results filtering: Unassigned is represented as Test.

The export captures a branch snapshot when its configuration dialog opens. A later inference completion does not change this package's contents.

## Files

Only selected content is written:

```text
<task>_Results_<UTC timestamp>_<unique suffix>/
  results.csv
  performance.csv
  predictions.csv          # OD predictions, one row per detection
  masks/                   # SG predictions
  visualizations/          # existing SG visualization or CL heatmap
  meta/
    classes.json
    inference.json
```

Results and summary CSVs are selected by default. CL predictions already belong to results.csv, so CL has no separate prediction export checkbox. OD has no visualization checkbox because its result record does not reference a saved visualization.

`results.csv` reuses Results column keys and raw values. It adds package-unique image_id, sample_id, image basename, model_id and weight_id. CL adds numeric prediction/target class ids. Requested artifact paths are relative to the export root. Image ids distinguish repeated basenames and multiple images within one sample. Missing target classes and unavailable metrics are empty; valid zero values remain zero. Numeric counts remain integers. CSV uses UTF-8 with BOM, quoted fields and locale-independent numbers with round-trip double precision. Text beginning with spreadsheet formula characters is prefixed with an apostrophe.

`performance.csv` uses metric/value/unit columns. It records scope, filters, inferred/evaluated/timed image counts, mean time and task metrics. SG also exports available per-class IoU. Metrics are computed from Core accumulators, not averages of per-image scores. `inference_time_ms` is the recorded per-image average for the inference batch, not individually measured image latency. Missing timings are excluded from the mean.

OD predictions.csv records image identity, detection index, class id/name, score, box center, width, height, rotation in radians, and original image dimensions. Coordinates are original-image pixels, with x right and y down from the top-left. Zero-detection images have no detection rows; they remain in results.csv when selected, and in meta/inference.json whenever predictions are exported.

## Prediction metadata

Metadata is included only with prediction or visualization artifacts. classes.json describes the model's ordered class mapping. SG masks are the existing 8-bit single-channel class-index PNGs after component filtering, in original-image coordinates; index 0 is background. CL rejected predictions use index -1.

inference.json contains model/weight identification, export scope, an image manifest and parameters recorded in each result. It contains no machine-local paths, project graph, training configuration, original images, full annotation assets or weights. Different images may come from different inference runs. Current UI inference settings are never substituted for recorded parameters. No redundant per-image metadata files or internal result.json are copied.

## Delivery and failures

The dialog displays available artifact counts. Selecting a content type with missing files blocks export until the scope or selection changes. Availability is checked again while copying. A missing/unreadable source, failed write or failed publish produces an error rather than a partial-success message.

File generation and copying run on a worker while a modal busy indicator prevents duplicate interaction. A private temporary directory is created below the selected parent. Only a completed package is renamed to its final unique directory; failure removes its temporary files. Existing exports are not overwritten.

Implementation: `modules/task/ui/pages/results_workspace.*` owns selection and UI; `modules/task/integration/exchange/results_export.*` writes the delivery format. Core result and Project storage schemas are unchanged.
