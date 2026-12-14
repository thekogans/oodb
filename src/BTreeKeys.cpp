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
#include <regex>
#include "thekogans/util/GUID.h"
#include "thekogans/util/StringUtils.h"
#include "thekogans/oodb/BTreeKeys.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE (
            thekogans::oodb::StringKey, 1, 0, BTree::Key::TYPE)

        util::i32 StringKey::PrefixCompare (const Key &key_) const {
            if (THEKOGANS_UTIL_LIKELY (key_.Type () == TYPE)) {
                const std::string &rhs = static_cast<const StringKey &> (key_).key;
                return ignoreCase ?
                    util::StringCompareIgnoreCase (key.c_str (), rhs.c_str (), key.size ()) :
                    util::StringCompare (key.c_str (), rhs.c_str (), key.size ());
            }
            std::string rhs = key_.ToString ();
            return ignoreCase ?
                util::StringCompareIgnoreCase (key.c_str (), rhs.c_str (), key.size ()) :
                util::StringCompare (key.c_str (), rhs.c_str (), key.size ());
        }

        util::i32 StringKey::Compare (const Key &key_) const {
            if (THEKOGANS_UTIL_LIKELY (key_.Type () == TYPE)) {
                const std::string &rhs = static_cast<const StringKey &> (key_).key;
                return ignoreCase ?
                    util::StringCompareIgnoreCase (key.c_str (), rhs.c_str ()) :
                    util::StringCompare (key.c_str (), rhs.c_str ());
            }
            std::string rhs = key_.ToString ();
            return ignoreCase ?
                util::StringCompareIgnoreCase (key.c_str (), rhs.c_str ()) :
                util::StringCompare (key.c_str (), rhs.c_str ());
        }

        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE (
            thekogans::oodb::GUIDKey, 1, util::GUID::SIZE, BTree::Key::TYPE)

        util::i32 GUIDKey::PrefixCompare (const Key &key_) const {
            return util::StringCompare (hexString.c_str (), key_.ToString ().c_str (), hexString.size ());
        }

        util::i32 GUIDKey::Compare (const Key &key_) const {
            return util::StringCompare (hexString.c_str (), key_.ToString ().c_str ());
        }

    } // namespace oodb
} // namespace thekogans
