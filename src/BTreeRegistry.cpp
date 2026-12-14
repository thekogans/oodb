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

#include "thekogans/util/LockGuard.h"
#include "thekogans/oodb/BTreeKeys.h"
#include "thekogans/oodb/BTreeRegistry.h"

namespace thekogans {
    namespace oodb {

        THEKOGANS_OODB_IMPLEMENT_FILE_OBJECT (thekogans::oodb::BTreeRegistry, 1, 0)

        util::Serializable::SharedPtr BTreeRegistry::GetValue (const std::string &key) {
            return Find (StringKey (key));
        }

        bool BTreeRegistry::InsertValue (
                const std::string &key,
                util::Serializable::SharedPtr value) {
            return Insert (new StringKey (key), value);
        }

        void BTreeRegistry::RemoveValue (const std::string &key) {
            Remove (StringKey (key));
        }

    } // namespace oodb
} // namespace thekogans
