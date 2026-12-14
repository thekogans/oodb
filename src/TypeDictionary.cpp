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

#include <string>
#include "thekogans/util/SizeT.h"
#include "thekogans/util/LockGuard.h"
#include "thekogans/util/Singleton.h"
#include "thekogans/oodb/File.h"
#include "thekogans/oodb/TypeDictionary.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::TypeDictionary, 1, 0)

        namespace {
            struct SystemTypeDictionary :
                    public util::DynamicCreatable::DefaultTypeDictionary,
                    public util::Singleton<SystemTypeDictionary> {
                SystemTypeDictionary () {
                    types.push_back (File::Header::TYPE);
                    types.push_back (oodb::TypeDictionary::TYPE);
                    // Add system types here.
                    for (std::size_t i = 0, count = types.size (); i < count; ++i) {
                        hashMap[types[i]] = FirstSystemId + i;
                    }
                }

                virtual IdType GetOrCreateTypeId (const util::HashedString &type) noexcept override {
                    auto it = hashMap.find (type);
                    return it != hashMap.end () ? it->second : None;
                }

                virtual const util::HashedString &ResolveTypeId (IdType id) noexcept override {
                    if (id > MaxReservedId) {
                        return util::HashedString::Empty;
                    }
                    id -= FirstSystemId;
                    return id < types.size () ? types[id] : util::HashedString::Empty;
                }
            };
        }

        util::DynamicCreatable::TypeDictionary::IdType TypeDictionary::GetOrCreateTypeId (const util::HashedString &type) {
            if (THEKOGANS_UTIL_UNLIKELY (type.empty ())) {
                return None;
            }
            IdType id = SystemTypeDictionary::Instance ()->GetOrCreateTypeId (type);
            if (THEKOGANS_UTIL_UNLIKELY (id != None)) {
                return id;
            }
            util::LockGuard<util::SpinLock> guard (spinLock);
            std::size_t size = types.size ();
            id = DynamicCreatable::DefaultTypeDictionary::GetOrCreateTypeId (type);
            if (size != types.size ()) {
                SetDirty ();
            }
            return id;
        }

        const util::HashedString &TypeDictionary::ResolveTypeId (IdType id) {
            if (THEKOGANS_UTIL_UNLIKELY (id < FirstUserId)) {
                return SystemTypeDictionary::Instance ()->ResolveTypeId (id);
            }
            util::LockGuard<util::SpinLock> guard (spinLock);
            return DynamicCreatable::DefaultTypeDictionary::ResolveTypeId (id);
        }

        std::size_t TypeDictionary::Size (util::Serializer & /*serializer*/) noexcept {
            util::LockGuard<util::SpinLock> guard (spinLock);
            std::size_t size = util::UI32_SIZE + util::SizeT (types.size ()).Size ();
            for (const auto &type : types) {
                size += type.Size ();
            }
            return size;
        }

        void TypeDictionary::Read (util::Serializer &serializer) {
            util::LockGuard<util::SpinLock> guard (spinLock);
            util::ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == util::MAGIC32)) {
                types.clear ();
                hashMap.clear ();
                util::SizeT count;
                serializer >> count;
                types.resize (count);
                for (std::size_t i = 0; i < count; ++i) {
                    util::HashedString type;
                    serializer  >> type;
                    types[i] = util::Serializable::TypeForType (type);
                    hashMap[types[i]] = FirstUserId + i;
                }
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt TypeDictionary in (%s).",
                    file->GetPath ().c_str ());
            }
        }

        void TypeDictionary::Write (util::Serializer &serializer) {
            util::LockGuard<util::SpinLock> guard (spinLock);
            serializer << util::MAGIC32 << util::SizeT (types.size ());
            for (const auto &type : types) {
                serializer << type;
            }
        }

    } // namespace oodb
} // namespace thekogans
