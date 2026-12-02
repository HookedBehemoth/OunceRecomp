// The draw list's sort: the engine's std::sort of the entries by key (libc++'s introsort, instantiated as f_812afcc0
// with its helpers f_812b0790 (sort5), f_812b0920 (insertion_sort_incomplete) and f_812b0cc0 (partial_sort, the heap
// sort)). Kept step for step so that entries with equal keys end in the engine's order.
#include <utility>

#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

namespace {

bool Less(const DrawEntry& a, const DrawEntry& b) {
    return a.key < b.key;
}

void Swap(DrawEntry* pA, DrawEntry* pB) {
    std::swap(*pA, *pB);
}

void Sort3(DrawEntry* pX, DrawEntry* pY, DrawEntry* pZ) {
    if (!Less(*pY, *pX)) {
        if (!Less(*pZ, *pY)) return;
        Swap(pY, pZ);
        if (Less(*pY, *pX)) Swap(pX, pY);
        return;
    }
    if (Less(*pZ, *pY)) {
        Swap(pX, pZ);
        return;
    }
    Swap(pX, pY);
    if (Less(*pZ, *pY)) Swap(pY, pZ);
}

void Sort4(DrawEntry* pX1, DrawEntry* pX2, DrawEntry* pX3, DrawEntry* pX4) {
    Sort3(pX1, pX2, pX3);
    if (Less(*pX4, *pX3)) {
        Swap(pX3, pX4);
        if (Less(*pX3, *pX2)) {
            Swap(pX2, pX3);
            if (Less(*pX2, *pX1)) Swap(pX1, pX2);
        }
    }
}

// f_812b0790
void Sort5(DrawEntry* pX1, DrawEntry* pX2, DrawEntry* pX3, DrawEntry* pX4, DrawEntry* pX5) {
    Sort4(pX1, pX2, pX3, pX4);
    if (Less(*pX5, *pX4)) {
        Swap(pX4, pX5);
        if (Less(*pX4, *pX3)) {
            Swap(pX3, pX4);
            if (Less(*pX3, *pX2)) {
                Swap(pX2, pX3);
                if (Less(*pX2, *pX1)) Swap(pX1, pX2);
            }
        }
    }
}

/// Insertion sort that stops at the range's start
void InsertionSort(DrawEntry* pFirst, DrawEntry* pLast) {
    if (pFirst == pLast) return;
    for (DrawEntry* pI = pFirst + 1; pI != pLast; ++pI) {
        DrawEntry* pJ = pI - 1;
        if (Less(*pI, *pJ)) {
            const DrawEntry entry = *pI;
            DrawEntry* pK = pJ;
            pJ = pI;
            do {
                *pJ = *pK;
                pJ = pK;
            } while (pJ != pFirst && Less(entry, *--pK));
            *pJ = entry;
        }
    }
}

/// Insertion sort of a range that is not the leftmost: an entry no greater than the range's first is to its left
void InsertionSortUnguarded(DrawEntry* pFirst, DrawEntry* pLast) {
    if (pFirst == pLast) return;
    for (DrawEntry* pI = pFirst + 1; pI != pLast; ++pI) {
        DrawEntry* pJ = pI - 1;
        if (Less(*pI, *pJ)) {
            const DrawEntry entry = *pI;
            DrawEntry* pK = pJ;
            pJ = pI;
            do {
                *pJ = *pK;
                pJ = pK;
            } while (Less(entry, *--pK));
            *pJ = entry;
        }
    }
}

// f_812b0920: true when the range is sorted; gives up after moving 8 entries
bool InsertionSortIncomplete(DrawEntry* pFirst, DrawEntry* pLast) {
    switch (pLast - pFirst) {
    case 0:
    case 1:
        return true;
    case 2:
        if (Less(*--pLast, *pFirst)) Swap(pFirst, pLast);
        return true;
    case 3:
        Sort3(pFirst, pFirst + 1, pLast - 1);
        return true;
    case 4:
        Sort4(pFirst, pFirst + 1, pFirst + 2, pLast - 1);
        return true;
    case 5:
        Sort5(pFirst, pFirst + 1, pFirst + 2, pFirst + 3, pLast - 1);
        return true;
    default:
        break;
    }
    DrawEntry* pJ = pFirst + 2;
    Sort3(pFirst, pFirst + 1, pJ);
    const s32 limit = 8;
    s32 count = 0;
    for (DrawEntry* pI = pJ + 1; pI != pLast; ++pI) {
        if (Less(*pI, *pJ)) {
            const DrawEntry entry = *pI;
            DrawEntry* pK = pJ;
            pJ = pI;
            do {
                *pJ = *pK;
                pJ = pK;
            } while (pJ != pFirst && Less(entry, *--pK));
            *pJ = entry;
            if (++count == limit) return ++pI == pLast;
        }
        pJ = pI;
    }
    return true;
}

// ---- the heap sort (introsort's fallback) ----

void SiftDown(DrawEntry* pFirst, isize length, DrawEntry* pStart) {
    isize child = pStart - pFirst;
    if (length < 2 || (length - 2) / 2 < child) return;
    child = 2 * child + 1;
    DrawEntry* pChild = pFirst + child;
    if (child + 1 < length && Less(*pChild, *(pChild + 1))) {
        ++pChild;
        ++child;
    }
    // already in heap order
    if (Less(*pChild, *pStart)) return;

    const DrawEntry top = *pStart;
    do {
        *pStart = *pChild;
        pStart = pChild;
        if ((length - 2) / 2 < child) break;
        child = 2 * child + 1;
        pChild = pFirst + child;
        if (child + 1 < length && Less(*pChild, *(pChild + 1))) {
            ++pChild;
            ++child;
        }
    } while (!Less(*pChild, top));
    *pStart = top;
}

/// Moves the hole at the root down to a leaf along the greater children (Floyd's): the leaf
DrawEntry* FloydSiftDown(DrawEntry* pFirst, isize length) {
    DrawEntry* pHole = pFirst;
    DrawEntry* pChild = pFirst;
    isize child = 0;
    while (true) {
        pChild += child + 1;
        child = 2 * child + 1;
        if (child + 1 < length && Less(*pChild, *(pChild + 1))) {
            ++pChild;
            ++child;
        }
        *pHole = *pChild;
        pHole = pChild;
        if (child > (length - 2) / 2) return pHole;
    }
}

void SiftUp(DrawEntry* pFirst, DrawEntry* pLast, isize length) {
    if (length > 1) {
        length = (length - 2) / 2;
        DrawEntry* pParent = pFirst + length;
        if (Less(*pParent, *--pLast)) {
            const DrawEntry entry = *pLast;
            do {
                *pLast = *pParent;
                pLast = pParent;
                if (length == 0) break;
                length = (length - 1) / 2;
                pParent = pFirst + length;
            } while (Less(*pParent, entry));
            *pLast = entry;
        }
    }
}

void PopHeap(DrawEntry* pFirst, DrawEntry* pLast, isize length) {
    if (length > 1) {
        const DrawEntry top = *pFirst;
        DrawEntry* pHole = FloydSiftDown(pFirst, length);
        --pLast;
        if (pHole == pLast) {
            *pHole = top;
        } else {
            *pHole = *pLast;
            ++pHole;
            *pLast = top;
            SiftUp(pFirst, pHole, pHole - pFirst);
        }
    }
}

// f_812b0cc0 (as partial_sort (first, last, last): the heap built, then sorted)
void HeapSort(DrawEntry* pFirst, DrawEntry* pLast) {
    const isize length = pLast - pFirst;
    if (length > 1) {
        for (isize start = (length - 2) / 2; start >= 0; --start) {
            SiftDown(pFirst, length, pFirst + start);
        }
    }
    for (isize n = length; n > 1; --n, --pLast) {
        PopHeap(pFirst, pLast, n);
    }
}

// ---- the partitions ----

/// Partitions around the first entry (the pivot): the entries less than it to its left, the others to its right.
/// The pivot's place; alreadyPartitioned: no entry had to move.
DrawEntry* PartitionWithEqualsOnRight(DrawEntry* pFirst, DrawEntry* pLast, bool* pAlreadyPartitioned) {
    DrawEntry* pBegin = pFirst;
    const DrawEntry pivot = *pFirst;
    // the first entry not less than the pivot (the median of three keeps the search in the range)
    while (Less(*++pFirst, pivot)) {
    }
    // the last entry less than the pivot
    if (pBegin == pFirst - 1) {
        while (pFirst < pLast && !Less(*--pLast, pivot)) {
        }
    } else {
        while (!Less(*--pLast, pivot)) {
        }
    }
    *pAlreadyPartitioned = pFirst >= pLast;
    while (pFirst < pLast) {
        Swap(pFirst, pLast);
        while (Less(*++pFirst, pivot)) {
        }
        while (!Less(*--pLast, pivot)) {
        }
    }
    DrawEntry* pPivot = pFirst - 1;
    if (pBegin != pPivot) *pBegin = *pPivot;
    *pPivot = pivot;
    return pPivot;
}

/// Partitions around the first entry when the entry left of the range equals it: the entries not greater than the
/// pivot to the left (all equal to it), the greater ones to the right. The first of the greater ones.
DrawEntry* PartitionWithEqualsOnLeft(DrawEntry* pFirst, DrawEntry* pLast) {
    DrawEntry* pBegin = pFirst;
    const DrawEntry pivot = *pFirst;
    if (Less(pivot, *(pLast - 1))) {
        while (!Less(pivot, *++pFirst)) {
        }
    } else {
        while (++pFirst < pLast && !Less(pivot, *pFirst)) {
        }
    }
    if (pFirst < pLast) {
        while (Less(pivot, *--pLast)) {
        }
    }
    while (pFirst < pLast) {
        Swap(pFirst, pLast);
        while (!Less(pivot, *++pFirst)) {
        }
        while (Less(pivot, *--pLast)) {
        }
    }
    DrawEntry* pPivot = pFirst - 1;
    if (pBegin != pPivot) *pBegin = *pPivot;
    *pPivot = pivot;
    return pFirst;
}

// f_812afcc0
void IntroSort(DrawEntry* pFirst, DrawEntry* pLast, isize depth, bool leftmost) {
    // below this length: insertion sort
    const isize insertionLimit = 24;
    // above this length: the pivot is Tukey's ninther, else the median of three
    const isize nintherThreshold = 128;
    while (true) {
        const isize length = pLast - pFirst;
        switch (length) {
        case 0:
        case 1:
            return;
        case 2:
            if (Less(*--pLast, *pFirst)) Swap(pFirst, pLast);
            return;
        case 3:
            Sort3(pFirst, pFirst + 1, pLast - 1);
            return;
        case 4:
            Sort4(pFirst, pFirst + 1, pFirst + 2, pLast - 1);
            return;
        case 5:
            Sort5(pFirst, pFirst + 1, pFirst + 2, pFirst + 3, pLast - 1);
            return;
        default:
            break;
        }
        if (length < insertionLimit) {
            if (leftmost) {
                InsertionSort(pFirst, pLast);
            } else {
                InsertionSortUnguarded(pFirst, pLast);
            }
            return;
        }
        if (depth == 0) {
            HeapSort(pFirst, pLast);
            return;
        }
        --depth;

        const isize half = length / 2;
        if (length > nintherThreshold) {
            Sort3(pFirst, pFirst + half, pLast - 1);
            Sort3(pFirst + 1, pFirst + (half - 1), pLast - 2);
            Sort3(pFirst + 2, pFirst + (half + 1), pLast - 3);
            Sort3(pFirst + (half - 1), pFirst + half, pFirst + (half + 1));
            Swap(pFirst, pFirst + half);
        } else {
            Sort3(pFirst + half, pFirst, pLast - 1);
        }

        // Not the leftmost range and the pivot equal to the entry left of it (the greatest of the sorted entries
        // there): the entries equal to the pivot need no further sort.
        if (!leftmost && !Less(*(pFirst - 1), *pFirst)) {
            pFirst = PartitionWithEqualsOnLeft(pFirst, pLast);
            continue;
        }

        bool alreadyPartitioned = false;
        DrawEntry* pPivot = PartitionWithEqualsOnRight(pFirst, pLast, &alreadyPartitioned);
        // a range that needed no swaps may be nearly sorted: try insertion sorts that give up early
        if (alreadyPartitioned) {
            const bool leftSorted = InsertionSortIncomplete(pFirst, pPivot);
            if (InsertionSortIncomplete(pPivot + 1, pLast)) {
                if (leftSorted) return;
                pLast = pPivot;
                continue;
            }
            if (leftSorted) {
                pFirst = pPivot + 1;
                continue;
            }
        }
        // the left part recursively, the right part in the loop
        IntroSort(pFirst, pPivot, depth, leftmost);
        leftmost = false;
        pFirst = pPivot + 1;
    }
}

/// floor(log2(n)) of n > 0
isize Log2(usize n) {
    isize log = 0;
    while (n > 1) {
        n >>= 1;
        ++log;
    }
    return log;
}

}  // namespace

// The call in f_8027ce10 (System::SortDrawList): depth 2 log2(n), the range the leftmost
void SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd) {
    const usize count = static_cast<usize>(pEnd - pBegin);
    if (count == 0) return;
    IntroSort(pBegin, pEnd, 2 * Log2(count), true);
}

}  // namespace nn::vfx
