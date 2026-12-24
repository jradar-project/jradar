// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
#pragma once
constexpr const char* kProduct = "jRadar";
constexpr const char* kVersion = "1.0.0";  // shown to the user
#if CYD_DEBUG && defined(CYD_TEST_RELEASE)
constexpr int kRelease = CYD_TEST_RELEASE;  // for tests of the update, see firmware/test/update_builds.sh
#else
constexpr int kRelease = 1;                 // number of the update, 0: a build of your own
#endif
