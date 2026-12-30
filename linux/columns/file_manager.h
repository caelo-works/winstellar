/* One spelling for the three extension interfaces. The build sets FM_HEADER to
 * nautilus.h, nemo.h or caja.h, which say what differs. */
#pragma once

#include FM_HEADER

#define FM_PASTE_(a, b) a##b
#define FM_PASTE(a, b) FM_PASTE_(a, b)
#define FmType(name) FM_PASTE(FM_CAMEL, name)     /* NautilusFileInfo */
#define fm_(name) FM_PASTE(FM_LOWER, name)        /* nautilus_file_info_get_name */
#define FM_(name) FM_PASTE(FM_UPPER, name)        /* NAUTILUS_TYPE_COLUMN_PROVIDER */

#define FM_INTERFACE(name) FM_PASTE(name, FM_INTERFACE_SUFFIX)
