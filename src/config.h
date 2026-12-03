// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace s3e {

bool ConfigGet(const std::string& section, const std::string& key, std::string* out);
int ConfigGetIntOr(const std::string& section, const std::string& key, int def);
void ConfigAddEmbedded(const std::string& text);

}  // namespace s3e
