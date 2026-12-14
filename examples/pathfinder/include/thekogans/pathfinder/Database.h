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

#if !defined (__thekogans_pathfinder_Database_h)
#define __thekogans_pathfinder_Database_h

#include <string>
#include "thekogans/util/Singleton.h"
#include "thekogans/oodb/File.h"
#include "thekogans/oodb/TypeDictionary.h"
#include "thekogans/oodb/BTreeAllocator.h"
#include "thekogans/oodb/BTreeRegistry.h"
#include "thekogans/oodb/SlabObjectDepot.h"
#include "thekogans/pathfinder/Options.h"

namespace thekogans {
    namespace pathfinder  {

        /// \struct Database Database.h thekogans/pathfinder/Database.h
        ///
        /// \brief
        /// Database puts all the relavant pieces together in to a convenient
        /// system wide \see{util::Singleton}.
        struct Database : public util::Singleton<Database> {
        protected:
            /// \brief
            /// \see{oodb::File} where the database lives.
            oodb::File::SharedPtr file;

        public:
            /// \brief
            /// ctor.
            /// \param[in] path Path to database file.
            /// \param[in] secure true == \see{oodb::File::Allocator} will zero fill freed blocks.
            /// \param[in] allocatorEntriesPerNode Number of entries per \see{oodb::BTreeAllocator::Node}.
            /// \param[in] registryValueIsObject
            /// \param[in] registryEntriesPerNode Number of entries per \see{oodb::BTree::Node}.
            Database (
                    const std::string &path = Options::Instance ()->dbPath,
                    bool secure = false,
                    std::size_t allocatorEntriesPerNode = oodb::BTreeAllocatorBTree::DEFAULT_ENTRIES_PER_NODE,
                    bool registryValueIsObject = true,
                    std::size_t registryEntriesPerNode = oodb::BTree::DEFAULT_ENTRIES_PER_NODE) :
                    file (oodb::File::Open (path)) {
                if (file == nullptr) {
                    file = oodb::File::Create (
                        util::HostEndian,
                        path,
                        secure,
                        new oodb::TypeDictionary,
                        new oodb::BTreeAllocator (allocatorEntriesPerNode),
                        new oodb::BTreeRegistry (registryValueIsObject, registryEntriesPerNode),
                        new oodb::SlabObjectDepot);
                }
            }

            /// \brief
            /// Return the file.
            /// \return file.
            inline oodb::File *GetFile () const {
                return file.Get ();
            }

            /// \brief
            /// Return the allocator.
            /// \return allocator.
            inline oodb::File::Allocator::SharedPtr GetAllocator () const {
                return file->GetAllocator ();
            }

            /// \brief
            /// Return the registry.
            /// \return registry.
            inline oodb::File::Registry::SharedPtr GetRegistry () const {
                return file->GetRegistry ();
            }
        };

    } // namespace pathfinder
} // namespace thekogans

#endif // !defined (__thekogans_pathfinder_Database_h)
