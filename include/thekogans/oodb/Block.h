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

/// \struct Block Block.h thekogans/oodb/Block.h
///
/// \brief
/// Block encapsulates the structure of the heap. It provides
/// an api to read and write as well as to navigate (Prev/Next)
/// heap blocks in linear order. Every block has the following
/// structure;
///
/// Block
/// +--------+------+--------+
/// | Header | Data | Footer |
/// +--------+------+--------+
///     16      var     16
///
/// Header/Footer
/// +-------+-------+------+
/// | magic | flags | size |
/// +-------+-------+------+
///     4       4       8
///
///
/// Header/Footer::SIZE = 16
///
/// Data
/// +-----+
/// | ... |
/// +-----+
///   var
///
/// This design provides two benefits;
/// 1. Heap integrity. Header and Footer provide a no man's
/// land that Block uses to make sure the block has not
/// been corrupted by [under|over]flow writes.
/// 2. Ability to navigate the heap in linear order. This
/// property is used in Free to help coalesce adjecent free
/// blocks.
/// TODO: In the future this same ability to navigate the heap
/// forwards and backwards in list like linear order can be
/// used to perform heap checks and potential corruption recovery.
/// The drawback of this design is that every allocation has
/// 32 bytes of overhead. Keep that in mind when designing
/// your objects as this design favors fewer larger objects
/// over many smaller objects.
struct _LIB_THEKOGANS_OODB_DECL Block {
protected:
    /// \brief
    /// Block \see{File}.
    File *file;
    /// \brief
    /// Block offset.
    OffsetType offset;
    /// \struct Block::Header Block.h thekogans/oodb/Block.h
    ///
    /// \brief
    /// Block header preceeds the user data and forms one half of
    /// it's structure. The other half is found in the second copy
    /// of the header located after the user data (footer). Block
    /// uses the information found in header to compare against what's
    /// found in footer. If the two match, the block is considered
    /// intact. If they don't an exception is thrown indicating heap
    /// corruption.
    struct _LIB_THEKOGANS_OODB_DECL Header {
        /// \brief
        /// A combination of FLAGS_FREE and allocator specific flags.
        util::Flags32 flags;
        /// \brief
        /// Block size (not including header and footer). Only user data.
        SizeType size;

        /// \brief
        /// Size of header on disk.
        static const std::size_t SIZE =
            util::UI32_SIZE + // magic
            util::UI32_SIZE + // flags
            SizeTypeSize;  // size

        /// \brief
        /// ctor.
        /// \param[in] flags_ Combination of FLAGS_FREE and allocator specific flags.
        /// \param[in] size_ Block user data size.
        Header (
            util::Flags32 flags_ = 0,
            SizeType size_ = 0) :
            flags (flags_),
            size (size_) {}

        /// \brief
        /// Return true if FLAGS_FREE set.
        /// \return true == FLAGS_FREE set.
        inline bool IsFree () const {
            return flags.Test (FLAGS_FREE);
        }
        /// \brief
        /// Set/clear the FLAGS_FREE flag.
        /// \param[in] free true == set, false == clear
        inline void SetFree (bool free) {
            flags.Set (FLAGS_FREE, free);
        }

        /// \brief
        /// Return true if FLAGS_ALLOCATOR_BLOCK is set.
        /// \return true if FLAGS_ALLOCATOR_BLOCK is set.
        inline bool IsAllocatorBlock () const {
            return flags.Test (FLAGS_ALLOCATOR_BLOCK);
        }
        /// \brief
        /// Set/clear the FLAGS_ALLOCATOR_BLOCK flag.
        /// \param[in] free true == set, false == clear
        inline void SetAllocatorBlock (bool allocatorBlock) {
            flags.Set (FLAGS_ALLOCATOR_BLOCK, allocatorBlock);
        }

        /// \brief
        /// Read the header from the disk.
        /// \param[in] file File to read from.
        /// \param[in] offset Offset where the header begins.
        /// \param[in] header true == true, we're parsing the header,
        /// flase == we're parsing the footer.
        void Read (
            File *file,
            OffsetType offset,
            bool header,
            util::ui32 expectedMagic = util::MAGIC32);
        /// \brief
        /// Write the header to the disk.
        /// \param[in] file File to write to.
        /// \param[in] offset Offset where the header begins.
        void Write (
            File *file,
            OffsetType offset,
            util::ui32 magic = util::MAGIC32) const;
    } header;

public:
    struct _LIB_THEKOGANS_OODB_DECL Exception : public util::Exception {
        /// \brief
        /// Header magic is corrupt.
        static constexpr THEKOGANS_UTIL_ERROR_CODE CORRUPT_HEADER = 1;
        /// \brief
        /// Footer magic is corrupt.
        static constexpr THEKOGANS_UTIL_ERROR_CODE CORRUPT_FOOTER = 2;
        /// \brief
        /// Header and Footer don't match.
        static constexpr THEKOGANS_UTIL_ERROR_CODE HEADER_FOOTER_MISMATCH = 3;

    private:
        OffsetType offset;
        util::ui32 magic;
        Header header;
        Header footer;

    public:
        Exception (
            THEKOGANS_UTIL_ERROR_CODE errorCode,
            const char *message,
            OffsetType offset_,
            util::ui32 magic_) :
            util::Exception (errorCode, message),
            offset (offset_),
            magic (magic_) {}
        Exception (
            THEKOGANS_UTIL_ERROR_CODE errorCode,
            const char *message,
            OffsetType offset_,
            const Header &header_,
            const Header &footer_) :
            util::Exception (errorCode, message),
            offset (offset_),
            magic (0),
            header (header_),
            footer (footer_) {}

        inline OffsetType GetOffset () const noexcept {
            return offset;
        }
        inline util::ui32 GetMagic () const noexcept {
            return magic;
        }
        inline util::Flags32 GetHeaderFlags () const noexcept {
            return header.flags;
        }
        inline SizeType GetHeaderSize () const noexcept {
            return header.size;
        }
        inline util::Flags32 GetFooterFlags () const noexcept {
            return footer.flags;
        }
        inline SizeType GetFooterSize () const noexcept {
            return footer.size;
        }
    };

    /// \brief
    /// If this flag is set, the block is free. Otherwise it's allocated.
    static constexpr util::ui32 FLAGS_FREE = 1;
    static constexpr util::ui32 FLAGS_ALLOCATOR_BLOCK = 2;
    /// \brief
    /// Exposed because header is private.
    static constexpr std::size_t HEADER_SIZE = Header::SIZE;
    /// \brief
    /// Block size on disk.
    static constexpr std::size_t SIZE = HEADER_SIZE + HEADER_SIZE;

    static constexpr OffsetType BLOCK_0_OFFSET = HEADER_SIZE;

    /// \brief
    /// ctor.
    /// \param[in] file_ Block \see{File}.
    /// \param[in] offset_ Block offset.
    /// \param[in] flags Combination of FLAGS_FREE and allocator specific flags.
    /// \param[in] size Block size (not including the size of the Block itself).
    Block (
        File *file_,
        OffsetType offset_ = 0,
        util::Flags32 flags = 0,
        SizeType size = 0) :
        file (file_),
        offset (offset_),
        header (flags, size) {}

    inline File *GetFile () const {
        return file;
    }

    /// \brief
    /// Read the block from \see{File} to get it's size.
    /// \param[in] file \see{File} containing the block.
    /// \param[in] offset Block offset.
    /// \return Block size.
    static SizeType GetSize (
        File *file,
        OffsetType offset);

    /// \brief
    /// Return the block offset.
    /// \return Block offset.
    inline OffsetType GetOffset () const {
        return offset;
    }
    /// \brief
    /// Set block offset.
    /// \param[in] offset_ New block offset.
    inline void SetOffset (OffsetType offset_) {
        offset = offset_;
    }

    /// \brief
    /// Return true if FLAGS_FREE is set.
    /// \return true if FLAGS_FREE is set.
    inline bool IsFree () const {
        return header.IsFree ();
    }
    /// \brief
    /// Set/clear the FLAGS_FREE flag.
    /// \param[in] free true == set, false == clear
    inline void SetFree (bool free) {
        header.SetFree (free);
    }

    /// \brief
    /// Return true if FLAGS_ALLOCATOR_BLOCK is set.
    /// \return true if FLAGS_ALLOCATOR_BLOCK is set.
    inline bool IsAllocatorBlock () const {
        return header.IsAllocatorBlock ();
    }
    /// \brief
    /// Set/clear the FLAGS_ALLOCATOR_BLOCK flag.
    /// \param[in] free true == set, false == clear
    inline void SetAllocatorBlock (bool allocatorBlock) {
        header.SetAllocatorBlock (allocatorBlock);
    }

    /// \brief
    /// Return the block size (not including Block::SIZE).
    /// \return Block size.
    inline SizeType GetSize () const {
        return header.size;
    }
    /// \brief
    /// Set block size.
    /// \param[in] size New block size.
    inline void SetSize (SizeType size) {
        header.size = size;
    }

    /// \brief
    /// Return true if this is the first block in the heap.
    /// \return true == first block in the heap.
    inline bool IsFirst () const {
        return offset == BLOCK_0_OFFSET;
    }
    /// \brief
    /// Return true if this is the last block in the heap.
    /// \return true == last block in the heap.
    inline bool IsLast () const {
        return offset + header.size + HEADER_SIZE == file->GetSizeEx ();
    }

    inline bool IsStraddlingPage () const {
        SizeType pageOffset = offset & file->GetPageMask ();
        return pageOffset < HEADER_SIZE || pageOffset + header.size + HEADER_SIZE > file->GetPageSize ();
    }

    /// \brief
    /// If not first, return the block right before this one.
    /// \param[out] prev Where to put the previous block.
    /// \return true == prev contains previous block.
    /// false == we're the first block.
    bool Prev (
        Block &prev,
        util::ui32 expectedMagic = util::MAGIC32) const;
    /// \brief
    /// If not last, return the block right after this one.
    /// \param[out] next Where to put the next block.
    /// \return true == next contains the next block.
    /// false == we're the last block.
    bool Next (
        Block &next,
        util::ui32 expectedMagic = util::MAGIC32) const;

    /// \brief
    /// Read the block.
    void Read (util::ui32 expectedMagic = util::MAGIC32);
    /// \brief
    /// Write the block.
    void Write (util::ui32 magic = util::MAGIC32) const;
    /// \brief
    /// Zero out the block (both header and footer).
    void Clear (char zero = 0) const;

    /// \brief
    /// Needs access to \see{Header}.
    friend bool operator != (
        const Header &header,
        const Header &footer);
};

/// \brief
/// Minimum user data size.
static constexpr std::size_t MIN_USER_DATA_SIZE = 32;
/// \brief
/// Minimum block size.
/// Block::SIZE happens to be 32 bytes, together with 32 for
/// MIN_USER_DATA_SIZE above means that the smallest block we can
/// allocate is 64 bytes.
static constexpr std::size_t MIN_BLOCK_SIZE = Block::SIZE + MIN_USER_DATA_SIZE;

/// \struct BlockRange Block.h thekogans/oodb/Block.h
///
/// \brief
/// A convenience class which uses \see{Block::GetSize} for range length.
struct _LIB_THEKOGANS_OODB_DECL BlockRange : public Range {
    /// \brief
    /// ctor.
    /// \param[in] file \see{File} to buffer.
    /// \param[in] offset File offset.
    /// \param[in] reading true == Range will be used for reading.
    /// false == Range will be used for writting.
    /// \param[in] allocator \see{util::Allocator} if we need to allocate.
    BlockRange (
        File *file,
        OffsetType offset,
        bool reading = true,
        util::Allocator::SharedPtr allocator = util::DefaultAllocator::Instance ()) :
        Range (file, offset, Block::GetSize (file, offset), reading, allocator) {}
};

/// \struct SafeBlockRange Block.h thekogans/oodb/Block.h
///
/// \brief
/// A convenience class which uses \see{Block::GetSize} for range length.
struct _LIB_THEKOGANS_OODB_DECL SafeBlockRange : public SafeRange {
    /// \brief
    /// ctor.
    /// \param[in] file \see{File} to buffer.
    /// \param[in] offset File offset.
    /// \param[in] reading true == Range will be used for reading.
    /// false == Range will be used for writting.
    /// \param[in] allocator \see{util::Allocator} if we need to allocate.
    SafeBlockRange (
        File *file,
        OffsetType offset,
        bool reading = true,
        util::Allocator::SharedPtr allocator = util::DefaultAllocator::Instance ()) :
        SafeRange (file, offset, Block::GetSize (file, offset), reading, allocator) {}
};
