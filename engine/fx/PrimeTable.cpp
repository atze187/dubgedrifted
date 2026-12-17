#include "engine/fx/PrimeTable.h"
#include <cstddef>

namespace dd {

namespace {
bool isPrime(int v)
{
    if (v < 2)
        return false;
    for (int d = 2; d * d <= v; ++d)
        if (v % d == 0)
            return false;
    return true;
}
} // namespace

void PrimeTable::build(int limit)
{
    if (limit < 2)
        return;
    const auto size = static_cast<std::size_t>(limit) + 1;
    if (next_.size() == size)
        return;

    std::vector<bool> composite(size, false);
    for (std::size_t p = 2; p * p < size; ++p)
        if (!composite[p])
            for (std::size_t m = p * p; m < size; m += p)
                composite[m] = true;

    next_.assign(size, 0);
    int nearest = 0;
    for (int v = limit; v >= 0; --v)
    {
        if (v >= 2 && !composite[static_cast<std::size_t>(v)])
            nearest = v;
        next_[static_cast<std::size_t>(v)] = nearest;
    }
}

int PrimeTable::next(int v) const
{
    if (v >= 0 && static_cast<std::size_t>(v) < next_.size() && next_[static_cast<std::size_t>(v)] != 0)
        return next_[static_cast<std::size_t>(v)];
    while (!isPrime(v))
        ++v;
    return v;
}

} // namespace dd
