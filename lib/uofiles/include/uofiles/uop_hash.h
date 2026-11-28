/**
* @file uop_hash.h
* @brief The hash that UOP packages index their entries by.
*/

#ifndef UOFILES_UOP_HASH_H
#define UOFILES_UOP_HASH_H

#include <cstdint>
#include <string_view>

namespace uofiles
{

/// The filename hash of a UOP entry: Bob Jenkins' lookup3 hashlittle2 with both seeds 0, returned as
///  (b << 32) | c. An empty name gives 0xDEADBEEF00000000, as the clients' variant (and Sphere's old HashFileName).
/// The hash is case-sensitive: the client names are lowercase ("build/multicollection/000126.bin").
std::uint64_t uop_hash(std::string_view name) noexcept;

} // namespace uofiles

#endif // UOFILES_UOP_HASH_H
