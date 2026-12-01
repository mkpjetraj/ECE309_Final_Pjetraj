// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"

#include <utility>

MemoryIndex::~MemoryIndex() {
    // free every node (post-order: both children before the node).
    destroy(root_);
}

bool MemoryIndex::insert(MemoryRecord rec) {
    // walk down from root_ (smaller ids left, larger right). Equal id:
    // return false and change nothing. Otherwise attach a new Node where the
    // walk fell off the tree, ++count_, return true.
    // Clue: memory ids arrive as 1, 2, 3, ..., so the tree is one long right
    // spine. A loop handles 5,000 nodes easily; so does recursion.

    // link points at the pointer we follow (root_, or some node's left/right),
    // so when it hits nullptr we can hook the new node right there
    Node** link = &root_;
    while (*link != nullptr) {
        if (rec.id == (*link)->rec.id) return false;   // already have this id
        if (rec.id < (*link)->rec.id) link = &(*link)->left;
        else link = &(*link)->right;
    }
    *link = new Node{std::move(rec), nullptr, nullptr};
    ++count_;
    return true;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    Node* n = root_;
    while (n != nullptr) {
        if (id == n->rec.id) return &n->rec;
        if (id < n->rec.id) n = n->left;
        else n = n->right;
    }
    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    // leaf, one child, two children (use the in-order successor or
    // predecessor). Spec Appendix C draws all three.
    // Clue: the successor (leftmost node of the right subtree) has no left
    // child but MAY have a right child: that child takes its place.
    // Clue: --count_ exactly once per successful remove. Counting inside
    // the helper AND here double-counts the two-children case.
    // Clue: when the removed node is the root, root_ itself must change.
    bool removed = false;
    root_ = remove_node(root_, id, &removed);
    if (removed) --count_;
    return removed;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    // empty tree = 0, one node = 1, otherwise 1 + the taller child.
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    // left subtree, then fn(node->rec), then right subtree.
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    // Clue: after freeing the nodes, set root_ = nullptr and count_ = 0, or
    // the destructor frees them a second time.
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

// ===== helpers =====

// children first, then the node itself
void MemoryIndex::destroy(Node* n) {
    if (n == nullptr) return;
    destroy(n->left);
    destroy(n->right);
    delete n;
}

std::size_t MemoryIndex::height_of(const Node* n) {
    if (n == nullptr) return 0;
    std::size_t l = height_of(n->left);
    std::size_t r = height_of(n->right);
    return 1 + (l > r ? l : r);
}

void MemoryIndex::in_order(const Node* n,
                           const std::function<void(const MemoryRecord&)>& fn) {
    if (n == nullptr) return;
    in_order(n->left, fn);
    fn(n->rec);
    in_order(n->right, fn);
}

// removes id from the subtree rooted at n and returns the new root of that
// subtree, so the parent just stores whatever comes back
MemoryIndex::Node* MemoryIndex::remove_node(Node* n, std::uint64_t id, bool* removed) {
    if (n == nullptr) return nullptr;   // fell off the tree, id isnt here

    if (id < n->rec.id) {
        n->left = remove_node(n->left, id, removed);
        return n;
    }
    if (id > n->rec.id) {
        n->right = remove_node(n->right, id, removed);
        return n;
    }

    // found it
    if (n->left == nullptr || n->right == nullptr) {
        // leaf or one child: the child (or nullptr) takes n's place
        Node* child = (n->left != nullptr) ? n->left : n->right;
        delete n;
        *removed = true;
        return child;
    }

    // two children: copy the successor's record up into n, then remove the
    // successor from the right subtree (it has no left child, so that
    // second remove is always the leaf or one child case above)
    Node* succ = n->right;
    while (succ->left != nullptr) succ = succ->left;
    n->rec = succ->rec;
    n->right = remove_node(n->right, succ->rec.id, removed);
    return n;
}
