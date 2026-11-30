// include/util/min_heap.h
//
// YOU IMPLEMENT (this whole file; it is a template, so the code lives in the
// header). Spec §4.1.
//
// A binary MIN-heap stored in an array (a std::vector), plus top_k(), which
// uses a size-k min-heap to pick the k largest items in O(n log k).
//
// Rules for this file:
//   * Write sift-up and sift-down yourself.
//   * Do NOT use std::priority_queue, std::make_heap / push_heap / pop_heap /
//     sort_heap, std::sort / stable_sort / partial_sort / nth_element, or
//     std::set / multiset / map / multimap (full list: spec §7.3).
//   * std::vector is fine as the storage array; std::swap, std::reverse and
//     std::pair are fine too.
//
// `Less` is a "less-than" function object, exactly like the one std::sort
// takes: less(a, b) is true when a should come before b. The heap keeps the
// SMALLEST element (by less) at the top.

#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

template <typename T, typename Less = std::less<T>>
class MinHeap {
public:
    explicit MinHeap(Less less = Less()) : less_(std::move(less)) {}

    // Adds value. O(log n).
    // put it at the end of the array then let it climb up to where it goes
    void push(T value) {
        data_.push_back(std::move(value));
        sift_up(data_.size() - 1);
    }

    // The smallest element. Throws std::out_of_range if empty. O(1).
    // smallest is always at index 0
    const T& top() const {
        if (data_.empty()) throw std::out_of_range("top on empty heap");
        return data_[0];
    }

    // Removes and returns the smallest element. Throws std::out_of_range if
    // empty. O(log n).
    // save the root, move the last item into the root spot, shrink, then
    // let that item sink back down
    T pop() {
        if (data_.empty()) throw std::out_of_range("pop on empty heap");

        T result = std::move(data_[0]);
        if (data_.size() == 1) {   // only one item, nothing to move into its spot
            data_.pop_back();
            return result;
        }
        data_[0] = std::move(data_.back());   // move not copy so big strings arent copied
        data_.pop_back();
        sift_down(0);
        return result;
    }

    std::size_t size() const noexcept { return data_.size(); }
    bool        empty() const noexcept { return data_.empty(); }
    void        clear() noexcept { data_.clear(); }

private:
    // children of i are 2i+1 and 2i+2, parent of i is (i-1)/2.
    // only ever compare with less_ (never <) so lambdas, std::greater and
    // structs with no operator< (like Scored in memory_store.cpp) all work

    // move item i up while its smaller than its parent.
    // stop at 0 so (i-1)/2 doesnt underflow
    void sift_up(std::size_t i) {
        while (i > 0) {
            std::size_t parent = (i - 1) / 2;
            if (!less_(data_[i], data_[parent])) break;   // parent is smaller or equal, done
            std::swap(data_[i], data_[parent]);
            i = parent;
        }
    }

    // move item i down while one of its children is smaller.
    // always swap with the SMALLER child, and check the right child exists
    void sift_down(std::size_t i) {
        while (2 * i + 1 < data_.size()) {   // has at least a left child
            std::size_t child = 2 * i + 1;
            std::size_t right = 2 * i + 2;
            if (right < data_.size() && less_(data_[right], data_[child])) child = right;

            if (!less_(data_[child], data_[i])) break;   // smaller child isnt smaller, done
            std::swap(data_[i], data_[child]);
            i = child;
        }
    }

    std::vector<T> data_;
    Less           less_;
};

// Returns the k LARGEST items of `items` (by `less`), largest first.
//   * k == 0 or items empty -> empty result
//   * k >= items.size()     -> every item, largest first
// Must keep a MinHeap of at most k items (the k largest seen so far, with
// the smallest of them on top), so it runs in O(n log k) time and O(k) extra
// space. Items that compare equal may come out in any order.
//
// heap holds the best k so far with the worst of them on top. a new item
// only gets in if it beats that worst one. each item costs at most log k
template <typename T, typename Less = std::less<T>>
std::vector<T> top_k(const std::vector<T>& items, std::size_t k, Less less = Less()) {
    if (k == 0) return {};   // return before anything calls top() on an empty heap

    MinHeap<T, Less> heap(less);   // pass less in, lambdas cant be default constructed
    for (const T& item : items) {
        if (heap.size() < k) {
            heap.push(item);                   // not full yet, keep it
        } else if (less(heap.top(), item)) {   // worst kept one is worse than item
            heap.pop();
            heap.push(item);
        }
    }

    // pops come out worst first, so flip it to get best first
    std::vector<T> out;
    while (!heap.empty()) out.push_back(heap.pop());
    std::reverse(out.begin(), out.end());
    return out;
}
