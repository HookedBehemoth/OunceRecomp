#pragma once

#include <bit>
#include <utility>

#include "nn/types.h"

// The engine's std::sort: libc++'s introsort as the game's SDK compiles it (insertion sort below 24 elements, Tukey's
// ninther above 128, partitions that keep equal elements on one side, heap sort once the depth limit 2 log2 n is
// spent). It is ported rather than left to the host's std::sort because the order it leaves equivalent elements in
// is the algorithm's own, and the vfx comparators (keys compared within a tolerance) are not strict weak orders, so
// the result depends on its exact steps.
namespace nn::util {
namespace detail {

template <class T, class Compare>
void Sort3(T* x, T* y, T* z, Compare& comp) {
    if (!comp(*y, *x)) {
        if (!comp(*z, *y)) return;
        std::swap(*y, *z);
        if (comp(*y, *x)) std::swap(*x, *y);
        return;
    }
    if (comp(*z, *y)) {
        std::swap(*x, *z);
        return;
    }
    std::swap(*x, *y);
    if (comp(*z, *y)) std::swap(*y, *z);
}

template <class T, class Compare>
void Sort4(T* x1, T* x2, T* x3, T* x4, Compare& comp) {
    Sort3(x1, x2, x3, comp);
    if (comp(*x4, *x3)) {
        std::swap(*x3, *x4);
        if (comp(*x3, *x2)) {
            std::swap(*x2, *x3);
            if (comp(*x2, *x1)) std::swap(*x1, *x2);
        }
    }
}

template <class T, class Compare>
void Sort5(T* x1, T* x2, T* x3, T* x4, T* x5, Compare& comp) {
    Sort4(x1, x2, x3, x4, comp);
    if (comp(*x5, *x4)) {
        std::swap(*x4, *x5);
        if (comp(*x4, *x3)) {
            std::swap(*x3, *x4);
            if (comp(*x3, *x2)) {
                std::swap(*x2, *x3);
                if (comp(*x2, *x1)) std::swap(*x1, *x2);
            }
        }
    }
}

// The leftmost range: the scan stops at first
template <class T, class Compare>
void InsertionSort(T* first, T* last, Compare& comp) {
    if (first == last) return;
    for (T* i = first + 1; i != last; ++i) {
        T* j = i - 1;
        if (comp(*i, *j)) {
            const T t = *i;
            T* k = j;
            j = i;
            do {
                *j = *k;
                j = k;
            } while (j != first && comp(t, *--k));
            *j = t;
        }
    }
}

// A range with an element before it that no element of the range is less than: the scan needs no bound
template <class T, class Compare>
void InsertionSortUnguarded(T* first, T* last, Compare& comp) {
    if (first == last) return;
    for (T* i = first + 1; i != last; ++i) {
        T* j = i - 1;
        if (comp(*i, *j)) {
            const T t = *i;
            T* k = j;
            j = i;
            do {
                *j = *k;
                j = k;
            } while (comp(t, *--k));
            *j = t;
        }
    }
}

// Insertion sort that gives up after moving 8 elements; true when the range is sorted
template <class T, class Compare>
bool InsertionSortIncomplete(T* first, T* last, Compare& comp) {
    switch (last - first) {
    case 0:
    case 1:
        return true;
    case 2:
        if (comp(*(last - 1), *first)) std::swap(*first, *(last - 1));
        return true;
    case 3:
        Sort3(first, first + 1, last - 1, comp);
        return true;
    case 4:
        Sort4(first, first + 1, first + 2, last - 1, comp);
        return true;
    case 5:
        Sort5(first, first + 1, first + 2, first + 3, last - 1, comp);
        return true;
    }
    T* j = first + 2;
    Sort3(first, first + 1, j, comp);
    constexpr s32 MoveLimit = 8;
    s32 moves = 0;
    for (T* i = j + 1; i != last; ++i) {
        if (comp(*i, *j)) {
            const T t = *i;
            T* k = j;
            j = i;
            do {
                *j = *k;
                j = k;
            } while (j != first && comp(t, *--k));
            *j = t;
            if (++moves == MoveLimit) return ++i == last;
        }
        j = i;
    }
    return true;
}

// Partitions around *first with the elements equal to the pivot on the left; returns the first element after them
template <class T, class Compare>
T* PartitionWithEqualsOnLeft(T* first, T* last, Compare& comp) {
    T* const begin = first;
    const T pivot = *first;
    if (comp(pivot, *(last - 1))) {
        while (!comp(pivot, *++first)) {
        }
    } else {
        while (++first < last && !comp(pivot, *first)) {
        }
    }
    if (first < last) {
        while (comp(pivot, *--last)) {
        }
    }
    while (first < last) {
        std::swap(*first, *last);
        while (!comp(pivot, *++first)) {
        }
        while (comp(pivot, *--last)) {
        }
    }
    T* const pivotPos = first - 1;
    if (begin != pivotPos) *begin = *pivotPos;
    *pivotPos = pivot;
    return first;
}

// Partitions around *first with the elements equal to the pivot on the right; returns the pivot's place and
// whether the range was already partitioned
template <class T, class Compare>
T* PartitionWithEqualsOnRight(T* first, T* last, Compare& comp, bool* pAlreadyPartitioned) {
    T* const begin = first;
    const T pivot = *first;
    while (comp(*++first, pivot)) {
    }
    if (begin == first - 1) {
        while (first < last && !comp(*--last, pivot)) {
        }
    } else {
        while (!comp(*--last, pivot)) {
        }
    }
    *pAlreadyPartitioned = first >= last;
    while (first < last) {
        std::swap(*first, *last);
        while (comp(*++first, pivot)) {
        }
        while (!comp(*--last, pivot)) {
        }
    }
    T* const pivotPos = first - 1;
    if (begin != pivotPos) *begin = *pivotPos;
    *pivotPos = pivot;
    return pivotPos;
}

template <class T, class Compare>
void SiftDown(T* first, Compare& comp, s64 length, T* start) {
    s64 child = start - first;
    if (length < 2 || (length - 2) / 2 < child) return;
    child = 2 * child + 1;
    T* childIt = first + child;
    if (child + 1 < length && comp(*childIt, *(childIt + 1))) {
        ++childIt;
        ++child;
    }
    if (comp(*childIt, *start)) return;
    const T top = *start;
    do {
        *start = *childIt;
        start = childIt;
        if ((length - 2) / 2 < child) break;
        child = 2 * child + 1;
        childIt = first + child;
        if (child + 1 < length && comp(*childIt, *(childIt + 1))) {
            ++childIt;
            ++child;
        }
    } while (!comp(*childIt, top));
    *start = top;
}

// Moves the hole at first down to a leaf along the larger children; returns the leaf
template <class T, class Compare>
T* FloydSiftDown(T* first, Compare& comp, s64 length) {
    T* hole = first;
    T* childIt = first;
    s64 child = 0;
    while (true) {
        childIt += child + 1;
        child = 2 * child + 1;
        if (child + 1 < length && comp(*childIt, *(childIt + 1))) {
            ++childIt;
            ++child;
        }
        *hole = *childIt;
        hole = childIt;
        if (child > (length - 2) / 2) return hole;
    }
}

template <class T, class Compare>
void SiftUp(T* first, T* last, Compare& comp, s64 length) {
    if (length > 1) {
        length = (length - 2) / 2;
        T* parent = first + length;
        if (comp(*parent, *--last)) {
            const T t = *last;
            do {
                *last = *parent;
                last = parent;
                if (length == 0) break;
                length = (length - 1) / 2;
                parent = first + length;
            } while (comp(*parent, t));
            *last = t;
        }
    }
}

template <class T, class Compare>
void HeapSort(T* first, T* last, Compare& comp) {
    const s64 length = last - first;
    if (length == 0) return;
    for (s64 start = (length - 2) / 2; start >= 0; --start) SiftDown(first, comp, length, first + start);
    for (s64 n = length; n > 1; --last, --n) {
        const T top = *first;
        T* hole = FloydSiftDown(first, comp, n);
        T* const back = last - 1;
        if (hole == back) {
            *hole = top;
        } else {
            *hole = *back;
            ++hole;
            *back = top;
            SiftUp(first, hole, comp, hole - first);
        }
    }
}

template <class T, class Compare>
void IntroSort(T* first, T* last, Compare& comp, s64 depth, bool leftmost) {
    constexpr s64 InsertionSortLimit = 24;
    constexpr s64 NintherThreshold = 128;
    while (true) {
        const s64 length = last - first;
        switch (length) {
        case 0:
        case 1:
            return;
        case 2:
            if (comp(*(last - 1), *first)) std::swap(*first, *(last - 1));
            return;
        case 3:
            Sort3(first, first + 1, last - 1, comp);
            return;
        case 4:
            Sort4(first, first + 1, first + 2, last - 1, comp);
            return;
        case 5:
            Sort5(first, first + 1, first + 2, first + 3, last - 1, comp);
            return;
        }
        if (length < InsertionSortLimit) {
            if (leftmost) {
                InsertionSort(first, last, comp);
            } else {
                InsertionSortUnguarded(first, last, comp);
            }
            return;
        }
        if (depth == 0) {
            HeapSort(first, last, comp);
            return;
        }
        --depth;
        const s64 half = length / 2;
        if (length > NintherThreshold) {
            Sort3(first, first + half, last - 1, comp);
            Sort3(first + 1, first + (half - 1), last - 2, comp);
            Sort3(first + 2, first + (half + 1), last - 3, comp);
            Sort3(first + (half - 1), first + half, first + (half + 1), comp);
            std::swap(*first, *(first + half));
        } else {
            Sort3(first + half, first, last - 1, comp);
        }
        // A range right of a sorted one whose pivot equals the left's largest: the elements equal to it go left
        // and need no more sorting
        if (!leftmost && !comp(*(first - 1), *first)) {
            first = PartitionWithEqualsOnLeft(first, last, comp);
            continue;
        }
        bool alreadyPartitioned = false;
        T* const pivot = PartitionWithEqualsOnRight(first, last, comp, &alreadyPartitioned);
        if (alreadyPartitioned) {
            const bool leftSorted = InsertionSortIncomplete(first, pivot, comp);
            if (InsertionSortIncomplete(pivot + 1, last, comp)) {
                if (leftSorted) return;
                last = pivot;
                continue;
            }
            if (leftSorted) {
                first = pivot + 1;
                continue;
            }
        }
        IntroSort(first, pivot, comp, depth, leftmost);
        leftmost = false;
        first = pivot + 1;
    }
}

}  // namespace detail

/// Sorts [first, last) by comp as the engine's std::sort does
template <class T, class Compare>
void Sort(T* first, T* last, Compare comp) {
    const u64 length = static_cast<u64>(last - first);
    if (length == 0) return;
    const s64 depth = 2 * (63 - std::countl_zero(length));
    detail::IntroSort(first, last, comp, depth, true);
}

}  // namespace nn::util
