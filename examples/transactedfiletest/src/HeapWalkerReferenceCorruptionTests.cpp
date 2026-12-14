#include <thekogans/util/Path.h>
#include <thekogans/oodb/File.h>
#include <thekogans/oodb/TypeDictionary.h>
#include <thekogans/oodb/BTreeAllocator.h>
#include <thekogans/oodb/BTreeRegistry.h>
#include <thekogans/oodb/SlabObjectDepot.h>
#include <thekogans/oodb/Objects.h>

using namespace thekogans;

bool ExpectHeapError (
    oodb::File *file,
    std::size_t expectedError);

struct ReferenceObject :
        public oodb::File::Object,
        public util::Subscriber<oodb::File::ObjectEvents> {
    THEKOGANS_OODB_DECLARE_FILE_OBJECT (ReferenceObject)

private:
    oodb::File::OffsetType reference{0};
    Object::WeakPtr object{nullptr};

public:
    ReferenceObject (Object::SharedPtr object_ = nullptr) {
        if (object_ != nullptr) {
            TrackObject (*object_);
        }
    }

    void TrackObject (Object &object_) {
        Object::SharedPtr obj = object.GetSharedPtr ();
        if (obj != nullptr) {
            obj->Producer<oodb::File::ObjectEvents>::Unsubscribe (*this);
        }
        object_.Producer<oodb::File::ObjectEvents>::Subscribe (*this);
        if (reference != object_.GetOffset ()) {
            reference = object_.GetOffset ();
            SetDirty ();
        }
        object.Reset (&object_);
    }

protected:
    // Serializable
    virtual void Read (util::Serializer &serializer) override {
        util::ui32 magic;
        serializer >> magic;
        if (THEKOGANS_UTIL_UNLIKELY (magic != util::MAGIC32)) {
            THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                "Corrupt ReferenceObject @" THEKOGANS_UTIL_UI64_FORMAT,
                offset);
        }
        serializer >> reference;
    }
    virtual void Write (util::Serializer &serializer) override {
        serializer << util::MAGIC32 << reference;
    }

    // oodb::File::Object
    virtual void GetBlockMap (
            BlockMap &allocatedBlockMap,
            BlockMap &referencedBlockMap) override {
        Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
        RecordReference (file, reference, referencedBlockMap);
    }

    // Subscriber<oodb::FileObjectEvents>
    virtual void OnFileObjectAllocBlock (Object::SharedPtr object) noexcept override {
        if (reference != object->GetOffset ()) {
            reference = object->GetOffset ();
            SetDirty ();
        }
    }

public:
    static constexpr std::size_t SIZE = util::UI32_SIZE + oodb::File::OffsetTypeSize;
};

THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (ReferenceObject, 1, ReferenceObject::SIZE)

void RunHeapWalkerReferenceCorruptionTests (const std::string &baseDir) {
    // Helper: create a file with treeA containing ("k1", val1) and ("k2", val2)
    auto makeTreeFile = [&] (
            const std::string &name,
            oodb::File::OffsetType &val1Offset,
            oodb::File::OffsetType &val2Offset) -> std::string {
        const std::string path = util::MakePath (baseDir, name);
        if (util::Path (path).Exists ()) {
            util::File::Delete (path);
        }
        oodb::File::SharedPtr file = oodb::File::Create (
            util::HostEndian, path, false,
            new oodb::TypeDictionary,
            new oodb::BTreeAllocator,
            new oodb::BTreeRegistry,
            new oodb::SlabObjectDepot,
            true);
        {
            oodb::File::Transaction tx (file.Get ());
            oodb::File::Registry *reg = file->GetRegistry ();
            oodb::BTree::SharedPtr treeA = oodb::File::Object::Create<oodb::BTree> (
                file.Get (), 0, oodb::StringKey::GetContext (), util::SerializableHeader (), true);
            reg->InsertValue ("treeA", treeA);

            oodb::StringObject::SharedPtr v1 =
                oodb::File::Object::Create<oodb::StringObject> (file.Get (), 0, "value_one");
            oodb::StringObject::SharedPtr v2 =
                oodb::File::Object::Create<oodb::StringObject> (file.Get (), 0, "value_two");
            treeA->Insert (new oodb::StringKey ("k1"), v1);
            treeA->Insert (new oodb::StringKey ("k2"), v2);
            tx.Commit ();

            val1Offset = v1->GetOffset ();
            val2Offset = v2->GetOffset ();
        }
        return path;
    };

    // Case 7: ERROR_DANGLING_BLOCK_REFERENCE
    {
        oodb::File::OffsetType val1Offset = 0;
        oodb::File::OffsetType val2Offset = 0;
        const std::string path = makeTreeFile ("corrupt_dangling_ref.db", val1Offset, val2Offset);

        {
            oodb::File::SharedPtr file = oodb::File::Open (path);
            // Flip val1's block header to FLAGS_FREE without updating treeA
            oodb::File::Block blk (file.Get (), val1Offset);
            blk.Read ();
            blk.SetFree (true);
            blk.Write ();
            THEKOGANS_UTIL_ASSERT (
                ExpectHeapError (file.Get (), oodb::File::HeapWalker::ERROR_DANGLING_BLOCK_REFERENCE),
                "Failed to detect ERROR_DANGLING_BLOCK_REFERENCE!");
        }
    }

    // Case 8: ERROR_DUPLICATE_BLOCK_REFERENCE
    {
        oodb::File::OffsetType val1Offset = 0;
        oodb::File::OffsetType val2Offset = 0;
        const std::string path = makeTreeFile ("corrupt_duplicate_ref.db", val1Offset, val2Offset);

        // Scan raw file for serialized val2Offset and overwrite with val1Offset
        {
            util::SimpleFile rawFile (util::HostEndian, path, util::SimpleFile::ReadWrite);
            std::vector<util::ui8> buf (rawFile.GetSize ());
            rawFile.Read (buf.data (), buf.size ());
            bool patched = false;
            for (std::size_t i = 0; i + sizeof (oodb::File::OffsetType) <= buf.size (); ++i) {
                oodb::File::OffsetType candidate = 0;
                std::memcpy (&candidate, buf.data () + i, sizeof (candidate));
                if (candidate == val2Offset) {
                    std::memcpy (buf.data () + i, &val1Offset, sizeof (val1Offset));
                    patched = true;
                    break;
                }
            }
            THEKOGANS_UTIL_ASSERT (patched, "Could not locate val2Offset in raw file!");
            rawFile.Seek (0, SEEK_SET);
            rawFile.Write (buf.data (), buf.size ());
        }

        {
            oodb::File::SharedPtr file = oodb::File::Open (path);
            THEKOGANS_UTIL_ASSERT (
                ExpectHeapError (file.Get (), oodb::File::HeapWalker::ERROR_DUPLICATE_BLOCK_REFERENCE),
                "Failed to detect ERROR_DUPLICATE_BLOCK_REFERENCE!");
        }
    }

    // Case 9 & Case 10: ERROR_DANGLING_WEAK_REFERENCE & ERROR_ORPHAN_WEAK_REFERENCE
    // Allocate a WeakRef control block directly via oodb::File::Object::WeakPtr
    // (or via a test Serializable holding Object::WeakPtr<oodb::FileBTree>)
    {
        const std::string path = util::MakePath (baseDir, "corrupt_weak_ref.db");
        if (util::Path (path).Exists ()) {
            util::File::Delete (path);
        }
        oodb::File::SharedPtr file = oodb::File::Create (
            util::HostEndian, path, false,
            new oodb::TypeDictionary,
            new oodb::BTreeAllocator,
            new oodb::BTreeRegistry,
            new oodb::SlabObjectDepot,
            true);
        oodb::File::Registry *reg = file->GetRegistry ();
        {
            oodb::File::Transaction tx (file.Get ());
            oodb::BTree::SharedPtr treeA = oodb::File::Object::Create<oodb::BTree> (
                file.Get (), 0, oodb::StringKey::GetContext (), util::SerializableHeader (), false);
            reg->InsertValue ("treeA", treeA);
            ReferenceObject::SharedPtr reference = oodb::File::Object::Create<ReferenceObject> (
                file.Get (), 0, treeA);
            reg->InsertValue ("treeAReference", reference);
            tx.Commit ();
        }
        {
            oodb::File::Transaction tx (file.Get ());
            reg->RemoveValue ("treeA");
            tx.Commit ();
        }
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (file.Get (), oodb::File::HeapWalker::ERROR_DANGLING_WEAK_REFERENCE),
            "Failed to detect ERROR_DANGLING_WEAK_REFERENCE!");
    }
    {
        const std::string path = util::MakePath (baseDir, "corrupt_orphan_weak_ref.db");
        if (util::Path (path).Exists ()) {
            util::File::Delete (path);
        }
        oodb::File::SharedPtr file = oodb::File::Create (
            util::HostEndian, path, false,
            new oodb::TypeDictionary,
            new oodb::BTreeAllocator,
            new oodb::BTreeRegistry,
            new oodb::SlabObjectDepot,
            true);
        oodb::File::Registry *reg = file->GetRegistry ();
        {
            oodb::File::Transaction tx (file.Get ());
            oodb::StringObject::SharedPtr string = oodb::File::Object::Create<oodb::StringObject> (
                file.Get (), 0, "foobar");
            ReferenceObject::SharedPtr reference = oodb::File::Object::Create<ReferenceObject> (
                file.Get (), 0, string);
            reg->InsertValue ("stringReference", reference);
            tx.Commit ();
        }
        THEKOGANS_UTIL_ASSERT (
            ExpectHeapError (file.Get (), oodb::File::HeapWalker::ERROR_ORPHAN_WEAK_REFERENCE),
            "Failed to detect ERROR_ORPHAN_WEAK_REFERENCE!");
    }
}
