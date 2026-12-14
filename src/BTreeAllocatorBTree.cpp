// Copyright 2011 Boris Kogan (boris@thekogans.net)
//
// This file is part of libthekogans_oodb.
//
// libthekogans_oodb is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// libthekogans_oodb is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with libthekogans_oodb. If not, see <http://www.gnu.org/licenses/>.

#include <cstring>
#include "thekogans/util/Exception.h"
#include "thekogans/oodb/BTreeAllocator.h"
#include "thekogans/oodb/BTreeAllocatorBTree.h"

namespace thekogans {
    namespace oodb {

        inline util::Serializer &operator << (
                util::Serializer &serializer,
                const BTreeAllocatorBTree::Header &header) {
            serializer << header.entriesPerNode << header.rootOffset << header.freeNodeOffset;
            return serializer;
        }

        inline util::Serializer &operator >> (
                util::Serializer &serializer,
                BTreeAllocatorBTree::Header &header) {
            serializer >> header.entriesPerNode >> header.rootOffset >> header.freeNodeOffset;
            return serializer;
        }

        inline bool operator == (
                const BTreeAllocatorBTree::Key &key1,
                const BTreeAllocatorBTree::Key &key2) {
            return key1.size == key2.size && key1.offset == key2.offset;
        }

        inline bool operator != (
                const BTreeAllocatorBTree::Key &key1,
                const BTreeAllocatorBTree::Key &key2) {
            return key1.size != key2.size || key1.offset != key2.offset;
        }

        inline bool operator < (
                const BTreeAllocatorBTree::Key &key1,
                const BTreeAllocatorBTree::Key &key2) {
            return key1.size < key2.size ||
                (key1.size == key2.size && key1.offset < key2.offset);
        }

        inline bool operator > (
                const BTreeAllocatorBTree::Key &key1,
                const BTreeAllocatorBTree::Key &key2) {
            return key1.size > key2.size ||
                (key1.size == key2.size && key1.offset > key2.offset);
        }

        inline util::Serializer &operator << (
               util::Serializer &serializer,
               const BTreeAllocatorBTree::Key &key) {
            serializer << key.size << key.offset;
            return serializer;
        }

        inline util::Serializer &operator >> (
                util::Serializer &serializer,
                BTreeAllocatorBTree::Key &key) {
            serializer >> key.size >> key.offset;
            return serializer;
        }

        inline util::Serializer &operator << (
                util::Serializer &serializer,
                const BTreeAllocatorBTree::Node::Entry &entry) {
            serializer << entry.key << entry.rightOffset;
            return serializer;
        }

        inline util::Serializer &operator >> (
                util::Serializer &serializer,
                BTreeAllocatorBTree::Node::Entry &entry) {
            serializer >> entry.key >> entry.rightOffset;
            entry.right = nullptr;
            return serializer;
        }
        void BTreeAllocatorBTree::Iterator::Clear () {
            // Leave the prefix in case they want to reuse the iterator.
            parents.clear ();
            node = NodeIndex (nullptr, 0);
            finished = true;
        }

        bool BTreeAllocatorBTree::Iterator::Next () {
            if (!finished) {
                ++node.second;
                Node *child = node.first->GetChild (node.second);
                if (child != nullptr) {
                    parents.push_back (NodeIndex (node.first, node.second));
                    do {
                        parents.push_back (NodeIndex (child, 0));
                        child = child->GetChild (0);
                    } while (child != nullptr);
                    node = parents.back ();
                    parents.pop_back ();
                }
                else {
                    while (node.second >= node.first->count && !parents.empty ()) {
                        node = parents.back ();
                        parents.pop_back ();
                    }
                    if (node.second >= node.first->count) {
                        Clear ();
                    }
                }
            }
            return !finished;
        }

        BTreeAllocatorBTree::Key BTreeAllocatorBTree::Iterator::GetKey () const {
            assert (finished || (node.first != nullptr && node.second < node.first->count));
            return finished ? Key{0, 0} : node.first->entries[node.second].key;
        }

        void BTreeAllocatorBTree::Iterator::Reset (
                Node *node_,
                util::ui32 index) {
            node = NodeIndex (node_, index);
            finished = false;
        }

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::BTreeAllocatorBTree::Node, 1, 0)

        BTreeAllocatorBTree::Node::Node (BTreeAllocatorBTree *btree_) :
                btree (btree_),
                entries ((Entry *)(this + 1)) {
            if (THEKOGANS_UTIL_LIKELY (btree != nullptr)) {
                util::SecureZeroMemory (entries, btree->header.entriesPerNode * sizeof (Entry));
            }
        }

        BTreeAllocatorBTree::Node::~Node () {
            Reset ();
        }

        std::size_t BTreeAllocatorBTree::Node::BlockSize (std::size_t entriesPerNode) {
                                            // key         rightOffset
            constexpr std::size_t ENTRY_SIZE = Key::SIZE + File::OffsetTypeSize;
                // magic             count             leftOffset             entries
            return util::UI32_SIZE + util::UI32_SIZE + File::OffsetTypeSize + entriesPerNode * ENTRY_SIZE;
        }

        std::size_t BTreeAllocatorBTree::Node::Size (std::size_t entriesPerNode) {
            return sizeof (Node) + entriesPerNode * sizeof (Entry);
        }

        BTreeAllocatorBTree::Node *BTreeAllocatorBTree::Node::Alloc (
                BTreeAllocatorBTree *btree,
                File *file,
                File::OffsetType offset) {
            Node *node = new (btree->nodeAllocator->Alloc ()) Node (btree);
            node->AddRef ();
            node->Init (file, offset);
            return node;
        }

        BTreeAllocatorBTree::Node *BTreeAllocatorBTree::Node::GetChild (util::ui32 index) {
            if (THEKOGANS_UTIL_UNLIKELY (index == 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (left == nullptr && leftOffset != 0)) {
                    left = Alloc (btree, file, leftOffset);
                }
                return left;
            }
            else {
                --index;
                if (THEKOGANS_UTIL_UNLIKELY (entries[index].right == nullptr && entries[index].rightOffset != 0)) {
                    entries[index].right = Alloc (btree, file, entries[index].rightOffset);
                }
                return entries[index].right;
            }
        }

        bool BTreeAllocatorBTree::Node::Find (
                const Key &key,
                util::ui32 &index) const {
            index = 0;
            util::ui32 last = count;
            while (index < last) {
                util::ui32 middle = index + ((last - index) >> 1);
                if (THEKOGANS_UTIL_UNLIKELY (key == entries[middle].key)) {
                    index = middle;
                    return true;
                }
                if (key < entries[middle].key) {
                    last = middle;
                }
                else {
                    index = middle + 1;
                }
            }
            return false;
        }

        bool BTreeAllocatorBTree::Node::Insert (Entry &entry) {
            util::ui32 index;
            // This search collapses all duplicate nodes in to one.
            // That means that you can insert the same node all you
            // want, but it will only be inserted the first time with
            // all subsequent ones being a noop.
            if (THEKOGANS_UTIL_LIKELY (!Find (entry.key, index))) {
                Node *child = GetChild (index);
                if (child == nullptr || !child->Insert (entry)) {
                    if (THEKOGANS_UTIL_LIKELY (!IsFull ())) {
                        InsertEntry (entry, index);
                    }
                    else {
                        // Node is full. Split it and insert the entry
                        // in to the proper daughter node. Return the
                        // entry at the split point to be added up the
                        // parent chain.
                        Node *right = Alloc (btree, file, 0);
                        Split (right);
                        util::ui32 splitIndex = btree->header.entriesPerNode / 2;
                        if (THEKOGANS_UTIL_LIKELY (index != splitIndex)) {
                            if (index < splitIndex) {
                                InsertEntry (entry, index);
                            }
                            else {
                                right->InsertEntry (entry, index - splitIndex);
                            }
                            entry = right->entries[0];
                            right->RemoveEntry (0);
                        }
                        right->leftOffset = entry.rightOffset;
                        right->left = entry.right;
                        entry.rightOffset = right->GetOffset ();
                        entry.right = right;
                        return false;
                    }
                }
            }
            return true;
        }

        bool BTreeAllocatorBTree::Node::Remove (const Key &key) {
            util::ui32 index;
            bool found = Find (key, index);
            Node *child = GetChild (found ? index + 1 : index);
            if (found) {
                if (child != nullptr) {
                    Node *leaf = child;
                    while (Node *leftChild = leaf->GetChild (0)) {
                        leaf = leftChild;
                    }
                    entries[index].key = leaf->entries[0].key;
                    child->Remove (leaf->entries[0].key);
                    SetDirty ();
                    if (child->IsPoor ()) {
                        RestoreBalance (index + 1);
                    }
                }
                else {
                    RemoveEntry (index);
                }
                return true;
            }
            else if (child != nullptr && child->Remove (key)) {
                if (child->IsPoor ()) {
                    RestoreBalance (index);
                }
                return true;
            }
            return false;
        }

        void BTreeAllocatorBTree::Node::RestoreBalance (util::ui32 index) {
            if (index == count) {
                Node *left = GetChild (index - 1);
                Node *right = GetChild (index);
                if (left != nullptr && right != nullptr) {
                    if (left->IsPlentiful ()) {
                        RotateRight (index - 1, left, right);
                    }
                    else {
                        Merge (index - 1, left, right);
                    }
                }
            }
            else {
                Node *left = GetChild (index);
                Node *right = GetChild (index + 1);
                if (left != nullptr && right != nullptr) {
                    if (left->IsPlentiful ()) {
                        RotateRight (index, left, right);
                    }
                    else if (right->IsPlentiful ()) {
                        RotateLeft (index, left, right);
                    }
                    else {
                        Merge (index, left, right);
                    }
                }
            }
        }

        void BTreeAllocatorBTree::Node::RotateRight (
                util::ui32 index,
                Node *left,
                Node *right) {
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            right->InsertEntry (entries[index], 0);
            util::ui32 lastIndex = left->count - 1;
            right->leftOffset = left->entries[lastIndex].rightOffset;
            right->left = left->entries[lastIndex].right;
            left->entries[lastIndex].rightOffset = right->offset;
            left->entries[lastIndex].right = right;
            entries[index] = left->entries[lastIndex];
            left->RemoveEntry (lastIndex);
            SetDirty ();
        }

        void BTreeAllocatorBTree::Node::RotateLeft (
                util::ui32 index,
                Node *left,
                Node *right) {
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            right->leftOffset = right->entries[0].rightOffset;
            right->left = right->entries[0].right;
            right->entries[0].rightOffset = right->offset;
            right->entries[0].right = right;
            left->Concatenate (entries[index]);
            entries[index] = right->entries[0];
            right->RemoveEntry (0);
            SetDirty ();
        }

        void BTreeAllocatorBTree::Node::Merge (
                util::ui32 index,
                Node *left,
                Node *right) {
            assert (left->count + right->count < btree->header.entriesPerNode);
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            left->Concatenate (entries[index]);
            left->Concatenate (right);
            RemoveEntry (index);
            btree->allocator->FreeNode (right->GetOffset ());
            right->SetDestroyed ();
            right->Release ();
        }

        void BTreeAllocatorBTree::Node::Split (Node *node) {
            util::ui32 splitIndex = btree->header.entriesPerNode / 2;
            node->count = count - splitIndex;
            std::memcpy (node->entries, entries + splitIndex, node->count * sizeof (Entry));
            count = splitIndex;
            SetDirty ();
            node->SetDirty ();
        }

        void BTreeAllocatorBTree::Node::Concatenate (Node *right) {
            std::memcpy (entries + count, right->entries, right->count * sizeof (Entry));
            count += right->count;
            right->count = 0;
            SetDirty ();
        }

        void BTreeAllocatorBTree::Node::InsertEntry (
                const Entry &entry,
                util::ui32 index) {
            std::memmove (entries + index + 1, entries + index, (count++ - index) * sizeof (Entry));
            entries[index] = entry;
            SetDirty ();
        }

        void BTreeAllocatorBTree::Node::RemoveEntry (util::ui32 index) {
            std::memmove (entries + index, entries + index + 1, (--count - index) * sizeof (Entry));
            SetDirty ();
        }

        void BTreeAllocatorBTree::Node::Reset () {
            if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                if (THEKOGANS_UTIL_LIKELY (left != nullptr)) {
                    left->Release ();
                    left = nullptr;
                }
                for (util::ui32 i = 0; i < count; ++i) {
                    if (THEKOGANS_UTIL_LIKELY (entries[i].right != nullptr)) {
                        entries[i].right->Release ();
                        entries[i].right = nullptr;
                    }
                }
                count = 0;
            }
        }

        void BTreeAllocatorBTree::Node::Harakiri () {
            this->~Node ();
            btree->nodeAllocator->Free (this);
        }

        void BTreeAllocatorBTree::Node::Read (util::Serializer &serializer) {
            Reset ();
            util::ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                serializer >> count;
                if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                    serializer >> leftOffset;
                    for (util::ui32 i = 0; i < count; ++i) {
                        serializer >> entries[i];
                    }
                }
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt BTreeAllocatorBTree::Node: @" THEKOGANS_UTIL_UI64_FORMAT,
                    GetOffset ());
            }
        }

        void BTreeAllocatorBTree::Node::Write (util::Serializer &serializer) {
            serializer << util::MAGIC32 << count;
            if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                if (THEKOGANS_UTIL_LIKELY (left != nullptr)) {
                    leftOffset = left->offset;
                }
                serializer << leftOffset;
                for (util::ui32 i = 0; i < count; ++i) {
                    if (THEKOGANS_UTIL_LIKELY (entries[i].right != nullptr)) {
                        entries[i].rightOffset = entries[i].right->offset;
                    }
                    serializer << entries[i];
                }
            }
        }

        void BTreeAllocatorBTree::Node::FreeObject (
                File *file,
                File::OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: BTreeAllocatorBTree::Node::FreeObject can "
                        "only be called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                File::ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({TYPE, VERSION}))) {
                    util::ui32 magic;
                    range >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                        util::ui32 count;
                        range >> count;
                        if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                            File::OffsetType leftOffset;
                            range >> leftOffset;
                            Node::FreeObject (file, leftOffset);
                            for (util::ui32 i = 0; i < count; ++i) {
                                Entry entry;
                                range >> entry;
                                Node::FreeObject (file, entry.rightOffset);
                            }
                        }
                        Object::FreeObject (file, offset);
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Corrupt BTreeAllocatorBTree::Node @" THEKOGANS_UTIL_UI64_FORMAT,
                            offset);
                    }
                }
            }
        }

        void BTreeAllocatorBTree::Node::FreeNode (
                File *file,
                File::OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: BTreeAllocatorBTree::Node::FreeNode can "
                        "only be called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                BTreeAllocator *allocator =
                    dynamic_cast<BTreeAllocator *> (file->GetAllocator ());
                assert (allocator != nullptr);
                allocator->FreeNode (offset);
                file->Producer<FileStructureEvents>::Produce (
                    std::bind (
                        &FileStructureEvents::OnFileOffsetDestroyed,
                        std::placeholders::_1,
                        file,
                        offset));
            }
        }

        void BTreeAllocatorBTree::Node::AllocBlock () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling BTreeAllocatorBTree::Node::AllocBlock on a destroyed node.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (offset == 0) {
                    {
                        util::LockGuard<util::SpinLock> guard (btree->allocator->spinLock);
                        offset = btree->allocator->AllocNode ();
                        size = BlockSize (btree->header.entriesPerNode);
                    }
                    Producer<ObjectEvents>::Produce (
                        std::bind (
                            &ObjectEvents::OnFileObjectAllocBlock,
                            std::placeholders::_1,
                            this));
                }
            }
        }

        void BTreeAllocatorBTree::Node::SetDirty () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling File::Object::SetDirty on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: File::Object::SetDirty can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        File::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                btree->Producer<FileTransactionEvents>::Subscribe (*this);
                Serializable::SetDirty ();
            }
        }

        void BTreeAllocatorBTree::Node::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            RecordReference (file, offset, allocatedBlockMap);
            for (util::ui32 i = 0; i <= count; ++i) {
                Node *child = GetChild (i);
                if (child != nullptr) {
                    child->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
        }

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::BTreeAllocatorBTree, 1, 0)

        BTreeAllocatorBTree::~BTreeAllocatorBTree () {
            if (THEKOGANS_UTIL_LIKELY (root != nullptr)) {
                root->Producer<File::ObjectEvents>::Unsubscribe (*this);
                root->Release ();
            }
        }

        BTreeAllocatorBTree::Key BTreeAllocatorBTree::Find (const Key &key) {
            Key result{util::UI64_MAX, 0};
            Node *node = root;
            while (node != nullptr) {
                util::ui32 index;
                if (node->Find (key, index)) {
                    return key;
                }
                if (index < node->count &&
                        node->entries[index].key > key && node->entries[index].key < result) {
                    result = node->entries[index].key;
                }
                node = node->GetChild (index);
            }
            return result;
        }

        void BTreeAllocatorBTree::Insert (const Key &key) {
            Node::Entry entry{key};
            if (THEKOGANS_UTIL_UNLIKELY (!root->Insert (entry))) {
                // The path to the leaf node is full.
                // Create a new root node and make the entry
                // its first.
                root->Producer<File::ObjectEvents>::Unsubscribe (*this);
                Node *node = Node::Alloc (this, file, 0);
                node->leftOffset = root->GetOffset ();
                node->left = root;
                node->InsertEntry (entry, 0);
                root = node;
                root->Producer<File::ObjectEvents>::Subscribe (*this);
            }
        }

        bool BTreeAllocatorBTree::Remove (const Key &key) {
            bool removed = root->Remove (key);
            if (THEKOGANS_UTIL_LIKELY (removed)) {
                if (THEKOGANS_UTIL_UNLIKELY (root->IsEmpty () && root->GetChild (0) != nullptr)) {
                    root->Producer<File::ObjectEvents>::Unsubscribe (*this);
                    Node *node = root;
                    root = root->GetChild (0);
                    root->Producer<File::ObjectEvents>::Subscribe (*this);
                    allocator->FreeNode (node->GetOffset ());
                    node->SetDestroyed ();
                    node->Release ();
                }
            }
            return removed;
        }

        bool BTreeAllocatorBTree::FindFirst (Iterator &it) const {
            it.Clear ();
            Node *node = root;
            if (THEKOGANS_UTIL_LIKELY (node != nullptr && node->count > 0)) {
                do {
                    it.parents.push_back (Iterator::NodeIndex (node, 0));
                    node = node->GetChild (0);
                } while (node != nullptr);
                it.finished = false;
            }
            if (!it.finished) {
                it.node = it.parents.back ();
                it.parents.pop_back ();
            }
            return !it.finished;
        }

        void BTreeAllocatorBTree::Read (util::Serializer &serializer) {
            util::ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                serializer >> header;
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt BTreeAllocatorBTree: @" THEKOGANS_UTIL_UI64_FORMAT,
                    offset);
            }
            if (root != nullptr) {
                root->Producer<File::ObjectEvents>::Unsubscribe (*this);
                root->Release ();
            }
            {
                util::Serializer::ContextGuard guard (serializer);
                util::SerializableHeader header{
                    Node::TYPE,
                    Node::VERSION,
                    Node::BlockSize (this->header.entriesPerNode)};
                nodeBlockSize = util::UI32_SIZE + serializer.Size (header) + header.size;
            }
            nodeAllocator.Reset (
                new util::SlabAllocatorImpl (
                    Node::Size (header.entriesPerNode),
                    header.nodesPerPage,
                    header.nodesPerPage / 4));
            root = Node::Alloc (this, file, header.rootOffset);
            root->Producer<File::ObjectEvents>::Subscribe (*this);
        }

        void BTreeAllocatorBTree::Write (util::Serializer &serializer) {
            header.rootOffset = root->GetOffset ();
            serializer << util::MAGIC32 << header;
        }

        void BTreeAllocatorBTree::FreeObject (
                File *file,
                File::OffsetType offset) {
            if (file != nullptr && offset != 0) {
                File::ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({TYPE, VERSION}))) {
                    util::ui32 magic;
                    range >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                        Header header;
                        range >> header;
                        Node::FreeObject (file, header.rootOffset);
                        Object::FreeObject (file, offset);
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Corrupt BTree header @" THEKOGANS_UTIL_UI64_FORMAT,
                            offset);
                    }
                }
            }
        }

        void BTreeAllocatorBTree::Init (
                File *file,
                File::OffsetType offset) {
            Object::Init (file, offset);
            if (offset == 0) {
                {
                    File::Range range (file, 0, 0);
                    util::SerializableHeader header{
                        Node::TYPE,
                        Node::VERSION,
                        Node::BlockSize (this->header.entriesPerNode)};
                    nodeBlockSize = util::UI32_SIZE + range.Size (header) + header.size;
                }
                nodeAllocator.Reset (
                    new util::SlabAllocatorImpl (
                        Node::Size (header.entriesPerNode),
                        header.nodesPerPage,
                        header.nodesPerPage / 4));
                root = Node::Alloc (this, file, 0);
                root->Producer<File::ObjectEvents>::Subscribe (*this);
            }
        }

        void BTreeAllocatorBTree::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            RecordReference (file, offset, allocatedBlockMap);
            if (offset != 0) {
                assert (root != nullptr);
                root->GetBlockMap (allocatedBlockMap, referencedBlockMap);
            }
        }

    } // namespace oodb
} // namespace thekogans
