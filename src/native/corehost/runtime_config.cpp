// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include "json_parser.h"
#include "pal.h"
#include "runtime_config.h"
#include "trace.h"
#include "utils.h"
#include "bundle/info.h"
#include <cassert>

// Roll-forward settings are selected in precedence order. The code is also annotated with these numbers.
// 0) Overrides (from command line or other)
// 1) The environment setting for DOTNET_ROLL_FORWARD
// 2) The referenced "frameworks" section
// 3) The config's "runtimeOptions" section

runtime_config_t::runtime_config_t()
    : m_runtime_options_roll_forward()
    , m_override_roll_forward()
    , m_is_framework_dependent(false)
    , m_valid(false)
    , m_roll_forward_to_prerelease(false)
{
    pal::string_t roll_forward_to_prerelease_env;
    if (pal::getenv(_X("DOTNET_ROLL_FORWARD_TO_PRERELEASE"), &roll_forward_to_prerelease_env))
    {
        auto roll_forward_to_prerelease_val = pal::xtoi(roll_forward_to_prerelease_env.c_str());
        m_roll_forward_to_prerelease = (roll_forward_to_prerelease_val == 1);
    }
}

void runtime_config_t::parse(
    const pal::string_t& path,
    const pal::string_t& dev_path,
    const std::optional<roll_forward_option>& override_roll_forward)
{
    m_path = path;
    m_dev_path = dev_path;

    // 0) Command-line and other overrides.
    m_override_roll_forward = override_roll_forward;

    // Parse the file
    m_valid = ensure_parsed();

    trace::verbose(_X("Runtime config [%s] is valid=[%d]"), path.c_str(), m_valid);
}

bool runtime_config_t::parse_opts(const json_node_t& opts)
{
    // Note: both runtime_config and dev_runtime_config call into the function.
    // dev_runtime_config is parsed first. The configProperties from the dev config take precedence
    // over the configProperties from the runtime config.
    if (opts.is_null())
    {
        return true;
    }

    if (!opts.is_object())
    {
        return false;
    }

    const json_node_t properties = opts[_X("configProperties")];
    if (properties.exists())
    {
        m_properties.reserve(properties.size());
        for (const json_node_t::member_t property : properties.members())
        {
            if (m_properties.count(property.name()) != 0)
                continue;

            const json_node_t value = property.value();
            m_properties[property.name()] = value.is_string() ? value.get_string() : value.to_string();
        }
    }

    const json_node_t probe_paths = opts[_X("additionalProbingPaths")];
    if (probe_paths.exists())
    {
        if (probe_paths.is_string())
        {
            m_probe_paths.push_front(probe_paths.get_string());
        }
        else if (probe_paths.is_array())
        {
            auto insert_at = m_probe_paths.begin();
            for (const json_node_t probe_path : probe_paths.elements())
            {
                m_probe_paths.insert(insert_at, probe_path.get_string());
            }
        }
        else
        {
            trace::error(_X("Invalid value for property 'additionalProbingPaths'."));
            return false;
        }
    }

    // 3) "rollForward" value from "runtimeOptions".
    const json_node_t roll_forward = opts[_X("rollForward")];
    if (roll_forward.exists())
    {
        roll_forward_option val = roll_forward_option_from_string(roll_forward.get_string());
        if (val == roll_forward_option::__Last)
        {
            trace::error(_X("Invalid value for property 'rollForward'."));
            return false;
        }

        m_runtime_options_roll_forward = val;
    }

    const json_node_t tfm = opts[_X("tfm")];
    if (tfm.exists())
    {
        m_tfm = tfm.get_string();
    }

    const json_node_t framework = opts[_X("framework")];
    const json_node_t frameworks = opts[_X("frameworks")];
    if (framework.exists() || frameworks.exists())
    {
        m_is_framework_dependent = true;

        if (!m_override_roll_forward.has_value())
        {
            // 1) DOTNET_ROLL_FORWARD environment variable.
            pal::string_t environment_roll_forward;
            if (pal::getenv(_X("DOTNET_ROLL_FORWARD"), &environment_roll_forward))
            {
                roll_forward_option val = roll_forward_option_from_string(environment_roll_forward);
                if (val == roll_forward_option::__Last)
                {
                    trace::error(_X("Invalid value for environment variable 'DOTNET_ROLL_FORWARD'."));
                    return false;
                }

                m_override_roll_forward = val;
            }
        }
    }

    // Read the "framework" section.
    if (framework.exists())
    {
        fx_reference_t fx_out;
        if (!parse_framework(framework, /*name_and_version_only*/ false, fx_out))
        {
            return false;
        }

        m_frameworks.push_back(fx_out);
    }

    // Read the "frameworks" section.
    if (frameworks.exists())
    {
        if (!read_framework_array(frameworks, /*name_and_version_only*/ false, m_frameworks))
        {
            return false;
        }
    }

    const json_node_t includedFrameworks = opts[_X("includedFrameworks")];
    if (includedFrameworks.exists())
    {
        if (m_is_framework_dependent)
        {
            trace::error(_X("It's invalid to specify both `framework`/`frameworks` and `includedFrameworks` properties."));
            return false;
        }

        if (!read_framework_array(includedFrameworks, /*name_and_version_only*/ true, m_included_frameworks))
        {
            return false;
        }
    }

    return true;
}

bool runtime_config_t::parse_framework(const json_node_t& fx_obj, bool name_and_version_only, fx_reference_t& fx_out)
{
    const json_node_t fx_name = fx_obj[_X("name")];
    if (!fx_name.exists())
    {
        trace::error(_X("No framework name specified: %s"), fx_obj.to_string().c_str());
        return false;
    }

    fx_out.set_fx_name(fx_name.get_string());

    const json_node_t fx_ver = fx_obj[_X("version")];
    if (!fx_ver.exists())
    {
        trace::error(_X("Framework '%s' is missing a version."), fx_out.get_fx_name().c_str());
        return false;
    }

    fx_out.set_fx_version(fx_ver.get_string());

    if (name_and_version_only)
        return true;

    // Release version should prefer release versions, unless the rollForwardToPrerelease is set
    // in which case no preference should be applied.
    if (!fx_out.get_fx_version_number().is_prerelease() && !m_roll_forward_to_prerelease)
    {
        fx_out.set_prefer_release(true);
    }

    if (m_override_roll_forward.has_value())
    {
        // 0) Command-line and other overrides, or 1) DOTNET_ROLL_FORWARD.
        fx_out.set_roll_forward(*m_override_roll_forward);
    }
    else
    {
        // 2) "rollForward" value from the framework reference.
        const json_node_t roll_forward = fx_obj[_X("rollForward")];
        if (roll_forward.exists())
        {
            roll_forward_option val = roll_forward_option_from_string(roll_forward.get_string());
            if (val == roll_forward_option::__Last)
            {
                trace::error(_X("Invalid value for property 'rollForward'."));
                return false;
            }

            fx_out.set_roll_forward(val);
        }
        else if (m_runtime_options_roll_forward.has_value())
        {
            // 3) "rollForward" value from "runtimeOptions".
            fx_out.set_roll_forward(*m_runtime_options_roll_forward);
        }
    }

    return true;
}

bool runtime_config_t::ensure_dev_config_parsed()
{
    trace::verbose(_X("Attempting to read dev runtime config: %s"), m_dev_path.c_str());

    pal::string_t retval;
    if (!pal::fullpath(&m_dev_path, true))
    {
        // It is valid for the runtimeconfig.dev.json to not exist.
        return true;
    }

    // runtimeconfig.dev.json is never bundled into the single-file app.
    // So, only a file on disk is processed.
    json_parser_t json;
    if (!json.parse_fully_trusted_file(m_dev_path))
    {
        return false;
    }

    const json_node_t runtime_opts = json.document()[_X("runtimeOptions")];
    if (runtime_opts.exists())
    {
        parse_opts(runtime_opts);
    }

    return true;
}

bool runtime_config_t::read_framework_array(const json_node_t& frameworks_json, bool name_and_version_only, fx_reference_vector_t& frameworks_out)
{
    for (const json_node_t fx_json : frameworks_json.elements())
    {
        fx_reference_t fx_out;
        if (!parse_framework(fx_json, name_and_version_only, fx_out))
            return false;

        if (std::find_if(
                frameworks_out.begin(),
                frameworks_out.end(),
                [&](const fx_reference_t& item) { return fx_out.get_fx_name() == item.get_fx_name(); })
            != frameworks_out.end())
        {
            trace::verbose(_X("Framework %s already specified."), fx_out.get_fx_name().c_str());
            return false;
        }

        frameworks_out.push_back(fx_out);
    }

    return true;
}

bool runtime_config_t::ensure_parsed()
{
    if (!ensure_dev_config_parsed())
    {
        trace::verbose(_X("Did not successfully parse the runtimeconfig.dev.json"));
    }

    trace::verbose(_X("Attempting to read runtime config: %s"), m_path.c_str());
    if (!bundle::info_t::config_t::probe(m_path) && !pal::fullpath(&m_path, true))
    {
        // Not existing is not an error.
        trace::verbose(_X("Runtime config does not exist at [%s]"), m_path.c_str());
        return true;
    }

    json_parser_t json;
    if (!json.parse_fully_trusted_file(m_path))
    {
        trace::error(_X("Failed to parse file [%s]. %s"), m_path.c_str(), json.get_error_message().c_str());
        return false;
    }

    const json_node_t runtimeOpts = json.document()[_X("runtimeOptions")];
    if (runtimeOpts.exists())
    {
        return parse_opts(runtimeOpts);
    }

    return false;
}

const pal::string_t& runtime_config_t::get_tfm() const
{
    assert(m_valid);
    return m_tfm;
}

bool runtime_config_t::get_is_framework_dependent() const
{
    return m_is_framework_dependent;
}

const std::list<pal::string_t>& runtime_config_t::get_probe_paths() const
{
    return m_probe_paths;
}

// Add each property to combined_properties unless the property already exists.
// The effect is the first value wins, which would typically be the app's value.
void runtime_config_t::combine_properties(std::unordered_map<pal::string_t, pal::string_t>& combined_properties) const
{
    for (const auto& kv : m_properties)
    {
        if (combined_properties.find(kv.first) == combined_properties.end())
        {
            combined_properties[kv.first] = kv.second;
        }
    }
}

void runtime_config_t::set_fx_version(pal::string_t version)
{
    assert(m_frameworks.size() > 0);

    m_frameworks[0].set_fx_version(version);
    m_frameworks[0].set_roll_forward(roll_forward_option::Disable);
}
