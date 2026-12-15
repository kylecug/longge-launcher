#include "common.h"
#include "ViewerFileType.h"

// 19 and 20: the text and picture icons in systemIcons.h
const ViewerFileType ViewerFileType::sText("txt", FileTypeClassification::Misc, 19);
const ViewerFileType ViewerFileType::sPicture("picture", FileTypeClassification::Misc, 20);
