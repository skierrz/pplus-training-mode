// Single out-of-line compilation unit for semantic color lookup tables in the
// extra module (eliminates 6x duplication of kState/kGrade/kSrc across extra TUs).
#define TM_DEFINE_STATE_COLORS_EXTRA 1
#include "main/ui/state_colors.h"
