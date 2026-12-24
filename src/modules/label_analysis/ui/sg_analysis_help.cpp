#include "modules/label_analysis/ui/sg_analysis_help.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace studio {
QString sg_feature_explanation(int feature) {
    static const char* descriptions[] = {
        "Occupied pixels per connected region; larger values mean larger annotations. Unit: pixels.",
        "Horizontal/vertical pixel-cell boundary length, including holes. Unit: pixels.",
        "Elongation = sqrt(largest/smallest covariance eigenvalue), with pixel-cell correction 1/12. Dimensionless; 1 is isotropic.",
        "Circularity = 4π × area / perimeter². Pixel-edge perimeter is used: an axis-aligned square gives π/4, not 1.",
        "Solidity = occupied area / convex hull area of pixel-cell corners. Smaller values indicate indentations or holes.",
        "Mean OpenCV grayscale intensity inside the region, 0–255. Compare brightness and acquisition conditions.",
        "Population standard deviation of pixel grayscale inside the region, in intensity units; describes local contrast.",
        "Entropy of the region's 16-bin gray histogram: −Σ p log₂ p, in bits (0–4). Not a spatial texture measure.",
        "Mean blue-channel intensity inside the region, 0–255.",
        "Mean green-channel intensity inside the region, 0–255.",
        "Mean red-channel intensity inside the region, 0–255.",
        "Mean CIELAB L from floating-point OpenCV BGR→Lab conversion; approximately 0–100 (lightness).",
        "Mean signed CIELAB a from floating-point conversion: green to red axis.",
        "Mean signed CIELAB b from floating-point conversion: blue to yellow axis.",
        "GLCM contrast = Σ(i−j)²p. 16 gray levels; horizontal distance-one within-region pairs. No pairs means unavailable.",
        "GLCM homogeneity = Σ p/[1+(i−j)²]. Horizontal distance-one pairs; higher values indicate similar neighbours.",
        "GLCM energy = Σ p², using normalized symmetric pair frequencies. Horizontal distance-one pairs; no pairs means unavailable.",
        "GLCM correlation = (E[ij]−μiμj)/(σiσj), horizontal distance-one pairs. Undefined if either marginal variance is zero."
    };
    if (feature < 0 || feature >= 18) { return {}; }
    return QString::fromUtf8(descriptions[feature]);
}
void show_sg_analysis_help(QWidget* parent, int view) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Label Analysis · guide"));
    dialog.resize(780, 620);
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QTabWidget* levels = new QTabWidget(&dialog);
    layout->addWidget(levels);
    const QString usage[] = {
        QStringLiteral("<h2>Find regions worth reviewing</h2><p>Select a dataset scope and foreground classes, then click <b>Analyze</b>. Choose a class and a Shape, Color or Texture feature. The default IQR rule shows only fence violations.</p><p>In a comparison scope, choose the group to review. Each group has its own ranking; scores are not comparable between groups. Click a card to open its source image with the region's yellow bounding box. Drag to pan and use Zoom in/out. This viewer is read only.</p><p><b>Example:</b> select Area to find unusually small or large annotations. Check whether the object is actually small, truncated at the image boundary, or incompletely labelled. No cards may simply mean that no values cross the current fence; it does not certify the labels.</p><p>Advanced changes the ranking method. Numerical details retains identities, feature values and scores. At most 200 cards from the selected group are displayed.</p>"),
        QStringLiteral("<h2>Compare dataset distributions</h2><p>Select <b>Train vs. Val</b> or <b>Train + Val vs. Test</b> in Dataset Filter and click Analyze. Choose the <b>same class and feature</b> for both groups. Each color uses the same horizontal range and bin boundaries.</p><p>The vertical axis is the percentage of valid regions in each group. Different dataset sizes therefore do not inflate a group's curve. Hover over a bin for its range and counts. Read valid/total counts beside the plot before interpreting a shift.</p><p><b>Example:</b> compare Gray mean for the same defect class. A brightness shift may indicate lighting or batch differences. Switch to Area to check whether annotation sizes also changed.</p><p>Advanced controls bins; Numerical details shows quantiles and distance measures. Changing display features uses the extracted records; changing Dataset Filter requires Analyze again.</p>"),
        QStringLiteral("<h2>Explore classes in two features</h2><p>Analyze the selected classes, then choose X and Y features. Each point is one connected annotated region with both measurements available. Color identifies the Task's class; circle/square identifies the dataset group.</p><p>Hover to read class, group and coordinates. Click a point to inspect the source image and its selected bounds. Coincident points may overlap; change features to separate them. Large collections are displayed using a deterministic, evenly spaced subset; the shown/valid count is explicit.</p><p><b>Example:</b> use Area versus Gray mean to check whether a class contains differently sized or differently illuminated subpopulations. The Details panel keeps class statistics and within-group class separation measures.</p>")
    };
    const QString interpretation = QStringLiteral(
        "<h2>How to interpret the evidence</h2><p><b>Statistical atypicality is not a label-error probability.</b> Rare valid objects, acquisition changes and incorrect labels can all appear unusual. Inspect the image and its context before deciding.</p>"
        "<p>Overlapping distributions mean similarity only in the selected scalar feature. A shifted median indicates location change; a wider middle half indicates greater spread; a long tail may indicate rare cases. Compare the same class across datasets; class-pair separation instead compares different classes within one dataset.</p>"
        "<p>Every connected region counts once, regardless of its area. Several regions may come from one image and are not independent images. Counts are not confidence intervals. Very small valid counts give unstable distributions; empty or undefined values are shown as unavailable, never as zero difference.</p>"
        "<p>Scatter coordinates are the two selected measurements, without PCA, automatic clustering or learned embeddings. Visible clusters do not establish true categories. Missing texture values are excluded, not replaced by zero. Histograms and scatter plots cannot establish whether the dataset is representative of production.</p>");
    const QString mathematics = QStringLiteral(
        "<h2>Definitions and limits</h2><p><b>Observation:</b> one same-label 8-connected region. Background is excluded. Bounds use unrotated original-image pixels. Region IDs are local to class and sample, not persistent object IDs. Candidate counts count images; valid counts count regions with the selected measurement.</p>"
        "<p><b>Mean:</b> Σx/n. <b>Std:</b> √[Σ(x−mean)²/n], population standard deviation. <b>Quantile:</b> linear interpolation of sorted values at p(n−1). Median is p=.5; Q1=.25, Q3=.75; IQR=Q3−Q1. No valid observations means unavailable.</p>"
        "<p><b>IQR:</b> fences Q1−1.5 IQR and Q3+1.5 IQR. Only violations are shown. Score is the distance outside the fence divided by IQR; if IQR=0 the raw excess is used. At least two valid regions are required.</p>"
        "<p><b>MAD:</b> 0.6744897501960817 |x−median(x)| / median(|x−median(x)|). Absolute scores are ranked, not classified. Zero MAD makes ranking unavailable.</p>"
        "<p><b>KNN:</b> mean distance to k=min(5,n−1) neighbours, excluding self. This implementation uses <b>one scalar feature</b>, so distance is |x−y| in original feature units. It is not multivariate anomaly detection. All rankings are computed separately per class and group.</p>"
        "<p><b>Histogram:</b> group bin count divided by that group's valid-region count; shared equal-width bins across the combined min/max. Bins are left-closed, right-open except the last, which includes the maximum. Constant support is expanded by ±0.5 for display.</p>"
        "<p><b>Wasserstein-1:</b> integral of |F(x)−G(x)| between empirical CDFs, in the original feature's units. <b>JS:</b> ½KL₂(P||M)+½KL₂(Q||M), M=(P+Q)/2, on common histogram bins, in [0,1]. JS depends on binning. Both require nonempty groups; no universal error threshold is applied. Distances in different feature units should not be ranked against each other.</p>"
        "<p><b>Fisher:</b> (mean A−mean B)²/(population variance A+population variance B), within one group. Each class needs at least two values. Distinct constant classes yield infinity; identical constants are undefined. Mean distance is |mean A−mean B| in feature units.</p>"
        "<p><b>Texture:</b> displayed GLCM metrics use horizontal distance-one pairs and 16 gray levels, symmetrized and normalized. Contrast, homogeneity and energy require pairs; correlation also requires nonzero marginal variances. The GLCM availability column counts any valid direction's pairs, not correlation validity. LBP availability requires a centre with all eight neighbours in the same region. Orientation is axial and is not flattened into a scalar feature.</p>");
    const QStringList names = {QObject::tr("How to use"), QObject::tr("How to judge"), QObject::tr("Definitions")};
    const QStringList content = {usage[view >= 0 && view < 3 ? view : 0], interpretation, mathematics};
    for (int i=0; i<3; ++i) {
        QTextBrowser* browser = new QTextBrowser(levels);
        browser->setHtml(content[i]);
        levels->addTab(browser, names[i]);
    }
    QDialogButtonBox* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(close);
    dialog.exec();
}
}
