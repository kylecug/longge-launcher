#pragma once

/// @brief The corner radius of a row's highlight, by the row's height and the theme's corner
///        size in percent. The small rows used to get 4 and 5 px, which a theme with less than
///        100 percent cut down to one or two, so the corners looked square: now the radius
///        rounds instead of truncating, small rows start out near pill shaped, and anything
///        above 0 percent keeps at least 3 px. 0 percent stays square, on purpose.
inline int DenseCornerRadius(int height, int percent)
{
    const int base = height >= 30 ? 8 : (height >= 18 ? 7 : 6);
    if (percent <= 0)
        return 0;
    int radius = (base * percent + 50) / 100;
    if (radius < 3)
        radius = 3;
    const int maxRadius = height / 2;
    return radius > maxRadius ? maxRadius : radius;
}

/// @brief The same for the grid cells' highlight (11 px at 100 percent).
inline int GridCornerRadius(int percent)
{
    if (percent <= 0)
        return 0;
    int radius = (11 * percent + 50) / 100;
    return radius < 4 ? 4 : radius;
}
