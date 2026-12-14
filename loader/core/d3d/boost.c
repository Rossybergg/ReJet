#include "boost.h"

int boost_small_target(int boosting, unsigned w, unsigned h)
{
    return boosting && w == 128 && h == 128;
}
