package spectate.mobile;

/** Layout in logical Android dp; the body becomes scrollable when vertical space is short. */
final class OverlayMenuLayout {
    final int width;
    final int bodyHeight;
    final int rowHeight;
    final boolean twoColumns;

    OverlayMenuLayout(int availableWidth, int availableHeight, float fontScale) {
        boolean landscape = availableWidth > availableHeight;
        width = Math.max(46, Math.min(availableWidth - 10, landscape ? 356 : 294));
        twoColumns = landscape && width >= 300 && fontScale <= 1.3f;
        rowHeight = fontScale > 1.3f ? 62 : 50;
        int rows = twoColumns ? 5 : 6;
        bodyHeight = Math.max(1, Math.min(availableHeight - 56, rows * (rowHeight + 4) + 8));
    }
}
