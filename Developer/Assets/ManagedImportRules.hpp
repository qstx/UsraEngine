#pragma once

#include <Assets/AssetImportRules.hpp>

namespace Ursa::Scripting
{
class DotNetHost;
}

namespace Ursa::Editor
{
Result<AssetImportRules> DiscoverManagedImportRules(Scripting::DotNetHost& host, UInt64 session,
                                                    String compiledFingerprint, UInt64 generation);
} // namespace Ursa::Editor
