// lru_cache.h - a Least-Recently-Used cache, written from scratch.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
// Reading a posting list from disk is the slowest step of a search, and
// users often search the same words again ("python", "java", ...).  So we
// keep recently used posting lists in memory, up to `capacity` of them.
// When the cache is full, the item that was used LONGEST AGO is thrown out.
//
// Data structures (the classic design):
//     hash map              key -> node              find a key in O(1)
//     doubly linked list    nodes in order of use    move / remove a node in O(1)
//
//     head <-> [most recent] <-> ... <-> [least recent] <-> tail
//              ^ get / put moves a node here               ^ evicted from here
//
// Both get() and put() are O(1).
//
// "template <Key, Value>" means: write the cache once, use it for any types.
// We use it for  word ID -> posting list  and  barrel number -> directory.
#pragma once
#include <mutex>
#include <unordered_map>

template <typename Key, typename Value>
class LRUCache {
public:
    long long hits = 0, misses = 0;

    explicit LRUCache(size_t capacity) : capacity(capacity) {
        head.next = &tail;    // two dummy nodes, so we never have to check
        tail.prev = &head;    // for "empty list" special cases
    }

    ~LRUCache() { clear(); }

    size_t size() const { return map.size(); }

    // Look up a key.  Returns true and fills `value` if it is cached
    // (and marks it as just used).
    bool get(const Key& key, Value& value) {
        std::lock_guard<std::mutex> guard(lock);   // the merge thread may use the cache too
        auto found = map.find(key);
        if (found == map.end()) {
            misses++;
            return false;
        }
        hits++;
        Node* node = found->second;
        unlink(node);
        push_front(node);
        value = node->value;
        return true;
    }

    void put(const Key& key, const Value& value) {
        std::lock_guard<std::mutex> guard(lock);
        auto found = map.find(key);
        if (found != map.end()) {                 // already cached: update + move to front
            found->second->value = value;
            unlink(found->second);
            push_front(found->second);
            return;
        }
        Node* node = new Node{key, value, nullptr, nullptr};
        map[key] = node;
        push_front(node);
        if (map.size() > capacity) {               // too many: drop the least recent
            Node* oldest = tail.prev;
            unlink(oldest);
            map.erase(oldest->key);
            delete oldest;
        }
    }

    void clear() {
        std::lock_guard<std::mutex> guard(lock);
        for (auto& entry : map) delete entry.second;
        map.clear();
        head.next = &tail;
        tail.prev = &head;
    }

private:
    struct Node {
        Key key;
        Value value;
        Node* prev;
        Node* next;
    };

    size_t capacity;
    std::unordered_map<Key, Node*> map;
    Node head{}, tail{};
    std::mutex lock;

    // ---- linked-list helpers --------------------------------------------------
    void unlink(Node* node) {
        node->prev->next = node->next;
        node->next->prev = node->prev;
    }

    void push_front(Node* node) {
        node->prev = &head;
        node->next = head.next;
        head.next->prev = node;
        head.next = node;
    }
};
