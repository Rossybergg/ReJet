#include "boost.h"

int boost_small_target(int boost_trails, int boosting, unsigned w, unsigned h)
{
    return !boost_trails && boosting && w == 128 && h == 128;
}
