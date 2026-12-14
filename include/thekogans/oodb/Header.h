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

/// \struct File::Header Header.h thekogans/oodb/Header.h
///
/// \brief
/// Header contains the global heap values.
struct _LIB_THEKOGANS_OODB_DECL Header :
        public Object,
        public util::Subscriber<ObjectEvents> {
    /// \brief
    /// Declare \see{RefCounted} pointers.
    THEKOGANS_OODB_DECLARE_FILE_OBJECT (Header)

    static constexpr OffsetType BLOCK_OFFSET = Block::BLOCK_0_OFFSET;

    /// \brief
    /// If set, zero out freed blocks.
    static constexpr util::ui32 FLAGS_SECURE = 1;

private:
    util::ui8 bitsPerSegment{0};
    util::ui8 bitsPerLevel{0};
    util::ui8 bitsPerPage{0};
    util::ui8 bitsPerAddress{0};
    /// \brief
    /// Heap flags.
    util::Flags32 flags{0};
    OffsetType dictionaryOffset{0};
    OffsetType allocatorOffset{0};
    /// \brief
    /// Contains the offset of the \see{Registry}.
    OffsetType registryOffset{0};
    OffsetType objectDepotOffset{0};
    util::SpinLock spinLock;

public:
    /// \brief
    /// The size of the header on disk.
    static constexpr std::size_t SIZE =
        util::UI32_SIZE +       // magic
        util::UI8_SIZE +        // bitsPerSegment
        util::UI8_SIZE +        // bitsPerLevel
        util::UI8_SIZE +        // bitsPerPage
        util::UI8_SIZE +        // bitsPerAddress
        util::UI32_SIZE +       // flags
        OffsetTypeSize + // dictionaryOffset
        OffsetTypeSize + // allocatorOffset
        OffsetTypeSize + // regisryOffset
        OffsetTypeSize;  // objectDepotOffset

    Header (
        std::size_t bitsPerSegment_ = 0,
        std::size_t bitsPerLevel_ = 0,
        std::size_t bitsPerPage_ = 0,
        std::size_t bitsPerAddress_ = 0,
        bool secure = false) :
        bitsPerSegment (static_cast<util::ui8> (bitsPerSegment_)),
        bitsPerLevel (static_cast<util::ui8> (bitsPerLevel_)),
        bitsPerPage (static_cast<util::ui8> (bitsPerPage_)),
        bitsPerAddress (static_cast<util::ui8> (bitsPerAddress_)),
        flags (secure ? FLAGS_SECURE : 0) {}

    static void GetPageMapParameters (
        const std::string &path,
        util::ui8 &bitsPerSegment,
        util::ui8 &bitsPerLevel,
        util::ui8 &bitsPerPage,
        util::ui8 &bitsPerAddress);

    /// \brief
    /// Return true if secure.
    /// \return true == secure.
    inline bool IsSecure () const {
        return flags.Test (FLAGS_SECURE);
    }

    /// \brief
    /// Read the types dictionary from the serializer.
    /// \param[in] serializer \see{Serializer} to read the types from.
    virtual void Read (Serializer &serializer) override;
    /// \brief
    /// Write the types dictionary to the serializer.
    /// \param[in] serializer \see{Serializer} to write the types to.
    virtual void Write (Serializer &serializer) override;

    virtual void Init (
        File *file,
        File::OffsetType offset) noexcept override;

    virtual void GetBlockMap (
        BlockMap &allocatedBlockMap,
        BlockMap &referencedBlockMap) override;

    virtual void OnFileObjectAllocBlock (Object::SharedPtr /*object*/) noexcept override {
        SetDirty ();
    }

    /// \brief
    /// Header is neither copy constructable, nor assignable.
    THEKOGANS_UTIL_DISALLOW_COPY_MOVE_AND_ASSIGN (Header)
};
