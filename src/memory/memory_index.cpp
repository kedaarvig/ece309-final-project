// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.
// BST keyed on id, kept balanced as an AVL tree. Rotations don't change the
// in-order sequence, so it behaves exactly like the plain BST did.

#include "memory/memory_index.h"

#include <utility>
#include <vector>

void MemoryIndex::update_height(Node* n) noexcept {
    const std::size_t l = height_of(n->left);
    const std::size_t r = height_of(n->right);
    n->height = 1 + (l > r ? l : r);
}

// n(a, r(b, c))  ->  r(n(a, b), c)
MemoryIndex::Node* MemoryIndex::rotate_left(Node* n) {
    Node* r = n->right;
    n->right = r->left;
    r->left = n;
    update_height(n);   // n is below r now, so it goes first
    update_height(r);
    return r;
}

// n(l(a, b), c)  ->  l(a, n(b, c))
MemoryIndex::Node* MemoryIndex::rotate_right(Node* n) {
    Node* l = n->left;
    n->left = l->right;
    l->right = n;
    update_height(n);
    update_height(l);
    return l;
}

MemoryIndex::Node* MemoryIndex::rebalance(Node* n) {
    update_height(n);
    const std::size_t lh = height_of(n->left);
    const std::size_t rh = height_of(n->right);

    if (lh > rh + 1) {
        // left-right case needs the extra rotation first
        if (height_of(n->left->left) < height_of(n->left->right)) n->left = rotate_left(n->left);
        return rotate_right(n);
    }
    if (rh > lh + 1) {
        if (height_of(n->right->right) < height_of(n->right->left)) n->right = rotate_right(n->right);
        return rotate_left(n);
    }
    return n;
}

MemoryIndex::Node* MemoryIndex::insert_node(Node* n, MemoryRecord& rec, bool* inserted) {
    if (n == nullptr) {
        *inserted = true;
        return new Node{std::move(rec), nullptr, nullptr, 1};
    }
    if (rec.id < n->rec.id)      n->left = insert_node(n->left, rec, inserted);
    else if (rec.id > n->rec.id) n->right = insert_node(n->right, rec, inserted);
    else return n;   // duplicate
    return rebalance(n);
}

MemoryIndex::Node* MemoryIndex::remove_min(Node* n, MemoryRecord* out) {
    if (n->left == nullptr) {
        *out = std::move(n->rec);
        Node* right = n->right;
        delete n;
        return right;
    }
    n->left = remove_min(n->left, out);
    return rebalance(n);
}

MemoryIndex::Node* MemoryIndex::remove_node(Node* n, std::uint64_t id, bool* removed) {
    if (n == nullptr) return nullptr;
    if (id < n->rec.id) {
        n->left = remove_node(n->left, id, removed);
    } else if (id > n->rec.id) {
        n->right = remove_node(n->right, id, removed);
    } else {
        *removed = true;
        if (n->left == nullptr || n->right == nullptr) {
            // leaf or one child
            Node* child = (n->left != nullptr) ? n->left : n->right;
            delete n;
            return child;
        }
        // two children: pull up the successor's record
        n->right = remove_min(n->right, &n->rec);
    }
    return rebalance(n);
}

void MemoryIndex::destroy(Node* n) {
    std::vector<Node*> stack;
    if (n != nullptr) stack.push_back(n);
    while (!stack.empty()) {
        Node* cur = stack.back();
        stack.pop_back();
        if (cur->left != nullptr) stack.push_back(cur->left);
        if (cur->right != nullptr) stack.push_back(cur->right);
        delete cur;
    }
}

MemoryIndex::~MemoryIndex() { destroy(root_); }

bool MemoryIndex::insert(MemoryRecord rec) {
    bool inserted = false;
    root_ = insert_node(root_, rec, &inserted);
    if (inserted) ++count_;
    return inserted;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* n = root_;
    while (n != nullptr) {
        if (id < n->rec.id)      n = n->left;
        else if (id > n->rec.id) n = n->right;
        else return &n->rec;
    }
    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false;
    root_ = remove_node(root_, id, &removed);
    if (removed) --count_;
    return removed;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const { return height_of(root_); }

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    std::vector<const Node*> stack;
    const Node* cur = root_;
    while (cur != nullptr || !stack.empty()) {
        while (cur != nullptr) {
            stack.push_back(cur);
            cur = cur->left;
        }
        cur = stack.back();
        stack.pop_back();
        fn(cur->rec);
        cur = cur->right;
    }
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}
