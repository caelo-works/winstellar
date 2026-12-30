// What NuxStellar shows about a frame in tables: the viewer's folder table and
// the columns of Nautilus, Nemo and Caja. Same names, order and rounding as
// WinStellar's Explorer columns, with the ones used to sort a night's frames
// first. Included by C and C++ code.
//
// NUX_FIELD(id, key, title, decimals, numeric, shown)
//   key       stable identifier, kept in users' file manager settings
//   decimals  digits shown for a number; -1 for text, or up to 6 significant digits
//   numeric   right-aligned
//   shown     visible by default in the viewer's table

NUX_FIELD(Stars,           "stars",            "Stars",               0, 1, 1)
NUX_FIELD(Hfr,             "hfr",              "HFR (px)",            2, 1, 1)
NUX_FIELD(HfrSd,           "hfr_sd",           "HFR SD",              2, 1, 0)
NUX_FIELD(Fwhm,            "fwhm",             "FWHM (px)",           2, 1, 1)
NUX_FIELD(Eccentricity,    "eccentricity",     "Eccentricity",        2, 1, 1)
NUX_FIELD(Object,          "object",           "Object",             -1, 0, 1)
NUX_FIELD(Filter,          "filter",           "Filter",             -1, 0, 1)
NUX_FIELD(Exposure,        "exposure",         "Exposure (s)",        2, 1, 1)
NUX_FIELD(DateObs,         "date_obs",         "Date observed (UTC)", -1, 0, 1)
NUX_FIELD(Gain,            "gain",             "Gain",                0, 1, 1)
NUX_FIELD(Offset,          "offset",           "Offset",              0, 1, 0)
NUX_FIELD(SensorTemp,      "sensor_temp",      "Sensor temp (°C)",    1, 1, 1)
NUX_FIELD(Telescope,       "telescope",        "Telescope",          -1, 0, 0)
NUX_FIELD(Instrument,      "instrument",       "Instrument",         -1, 0, 0)
NUX_FIELD(FocalLength,     "focal_length",     "Focal length (mm)",   0, 1, 0)
NUX_FIELD(FocalRatio,      "focal_ratio",      "Focal ratio (f/)",    1, 1, 0)
NUX_FIELD(FocuserPosition, "focuser_position", "Focuser position",    0, 1, 0)
NUX_FIELD(ImageType,       "image_type",       "Image type",         -1, 0, 0)
NUX_FIELD(BayerPattern,    "bayer_pattern",    "Bayer pattern",      -1, 0, 0)
NUX_FIELD(Software,        "software",         "Software",           -1, 0, 0)
NUX_FIELD(PixelMean,       "pixel_mean",       "Pixel mean",          0, 1, 0)
NUX_FIELD(PixelSd,         "pixel_sd",         "Pixel SD",            0, 1, 0)
NUX_FIELD(PixelMedian,     "pixel_median",     "Pixel median",        0, 1, 1)
NUX_FIELD(PixelMad,        "pixel_mad",        "Pixel MAD",           0, 1, 0)
NUX_FIELD(PixelMin,        "pixel_min",        "Min",                -1, 1, 0)
NUX_FIELD(PixelMax,        "pixel_max",        "Max",                -1, 1, 0)
NUX_FIELD(Dimensions,      "dimensions",       "Dimensions",         -1, 1, 0)
