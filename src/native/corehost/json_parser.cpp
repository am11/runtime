// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include <json_parser.h>
#include "utils.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>

#include <jsonh/json.h>

namespace {

void get_line_column_from_offset(const char* data, size_t size, size_t offset, int *line, int *column)
{
    assert(offset <= size);

    *line = *column = 1;

    for (size_t i = 0; i < offset; i++)
    {
        (*column)++;

        if (data[i] == '\n')
        {
            (*line)++;
            *column = 1;
        }
        else if (data[i] == '\r' && (i + 1) < offset && data[i + 1] == '\n')
        {
            (*line)++;
            *column = 1;

            i++; // Discard carriage return
        }
    }
}

const pal::char_t* get_parse_error_message(size_t error)
{
    switch (error)
    {
    case json_parse_error_expected_comma_or_closing_bracket:
        return _X("Missing a comma or a closing bracket.");
    case json_parse_error_expected_colon:
        return _X("Missing a colon after a name of object member.");
    case json_parse_error_expected_opening_quote:
        return _X("Missing a quote at the start of a string.");
    case json_parse_error_invalid_string_escape_sequence:
        return _X("Invalid escape character in string.");
    case json_parse_error_invalid_number_format:
        return _X("Invalid number.");
    case json_parse_error_invalid_value:
        return _X("Invalid value.");
    case json_parse_error_premature_end_of_buffer:
        return _X("Unexpected end of input.");
    case json_parse_error_invalid_string:
        return _X("Invalid string.");
    case json_parse_error_allocator_failed:
        return _X("Out of memory.");
    case json_parse_error_unexpected_trailing_characters:
        return _X("Unexpected characters after the root value.");
    case json_parse_error_recursion:
        return _X("Too many nested objects or arrays.");
    case json_parse_error_unterminated_comment:
        return _X("Unterminated comment.");
    default:
        return _X("Unknown error.");
    }
}

void* allocate_document(void* user_data, size_t size)
{
    *static_cast<size_t*>(user_data) = size;
    return ::malloc(size);
}

} // empty namespace

const pal::char_t* json_node_t::member_t::name() const
{
    return m_parser->get_string(m_element->name);
}

json_node_t json_node_t::member_t::value() const
{
    return json_node_t(m_element->value, m_parser);
}

json_node_t::member_iterator_t& json_node_t::member_iterator_t::operator++()
{
    m_element = m_element->next;
    return *this;
}

json_node_t json_node_t::element_iterator_t::operator*() const
{
    return json_node_t(m_element->value, m_parser);
}

json_node_t::element_iterator_t& json_node_t::element_iterator_t::operator++()
{
    m_element = m_element->next;
    return *this;
}

bool json_node_t::is_null() const
{
    return m_value != nullptr && m_value->type == json_type_null;
}

bool json_node_t::is_bool() const
{
    return m_value != nullptr && (m_value->type == json_type_true || m_value->type == json_type_false);
}

bool json_node_t::is_string() const
{
    return m_value != nullptr && m_value->type == json_type_string;
}

bool json_node_t::is_object() const
{
    return m_value != nullptr && m_value->type == json_type_object;
}

bool json_node_t::is_array() const
{
    return m_value != nullptr && m_value->type == json_type_array;
}

bool json_node_t::get_bool() const
{
    return m_value != nullptr && m_value->type == json_type_true;
}

const pal::char_t* json_node_t::get_string() const
{
    if (!is_string())
        return _X("");

    return m_parser->get_string(static_cast<const json_string_s*>(m_value->payload));
}

json_node_t json_node_t::operator[](const pal::char_t* name) const
{
    for (const member_t& member : members())
    {
        if (pal::strcmp(member.name(), name) == 0)
            return member.value();
    }

    return json_node_t(nullptr, m_parser);
}

size_t json_node_t::size() const
{
    if (is_object())
        return static_cast<const json_object_s*>(m_value->payload)->length;

    if (is_array())
        return static_cast<const json_array_s*>(m_value->payload)->length;

    return 0;
}

json_node_t::range_t<json_node_t::member_iterator_t> json_node_t::members() const
{
    const json_object_element_s* start = is_object() ? static_cast<const json_object_s*>(m_value->payload)->start : nullptr;
    return range_t<member_iterator_t>(member_iterator_t(start, m_parser), member_iterator_t(nullptr, m_parser));
}

json_node_t::range_t<json_node_t::element_iterator_t> json_node_t::elements() const
{
    const json_array_element_s* start = is_array() ? static_cast<const json_array_s*>(m_value->payload)->start : nullptr;
    return range_t<element_iterator_t>(element_iterator_t(start, m_parser), element_iterator_t(nullptr, m_parser));
}

pal::string_t json_node_t::to_string() const
{
    pal::string_t result;
    if (m_value == nullptr)
        return result;

    char* text = static_cast<char*>(json_write_minified(m_value, nullptr));
    if (text == nullptr)
        return result;

#ifdef _WIN32
    pal::clr_palstring(text, &result);
#else
    result.assign(text);
#endif
    ::free(text);
    return result;
}

const pal::char_t* json_parser_t::get_string(const json_string_s* str) const
{
#ifdef _WIN32
    const char* root = reinterpret_cast<const char*>(m_root);
    assert(str->string >= root && str->string + str->string_size < root + m_root_size);

    if (m_wide_strings == nullptr)
    {
        m_wide_strings = static_cast<pal::char_t*>(::calloc(m_root_size, sizeof(pal::char_t)));
        if (m_wide_strings == nullptr)
            return _X("");
    }

    // The slot after the string, which holds its null terminator in m_root, keeps the
    // UTF-16 copy terminated.
    pal::char_t* wide = m_wide_strings + (str->string - root);
    if (str->string_size != 0 && wide[0] == _X('\0'))
    {
        ::MultiByteToWideChar(CP_UTF8, 0, str->string, static_cast<int>(str->string_size), wide, static_cast<int>(str->string_size));
    }

    return wide;
#else
    return str->string;
#endif
}

bool json_parser_t::parse_fully_trusted_raw_data(const char* data, size_t size, const pal::string_t& context)
{
    // This code assumes that the provided data is fully trusted; that is, that no portion
    // of it has been provided by a hostile agent.

    assert(data != nullptr);
    assert(m_root == nullptr);

    constexpr size_t flags = json_parse_flags_allow_c_style_comments;

    // The provided data may not be null-terminated. The input data is always expected
    // to be UTF-8 encoded.
    json_parse_result_s result;
    m_root = json_parse_ex(data, size, flags, allocate_document, &m_root_size, &result);
    if (m_root == nullptr && result.error == json_parse_error_unexpected_trailing_characters)
    {
        // Ignore anything after the root value.
        m_root = json_parse_ex(data, result.error_offset, flags, allocate_document, &m_root_size, &result);
    }

    if (m_root == nullptr)
    {
        int line, column;
        size_t offset = result.error_offset;

        get_line_column_from_offset(data, size, offset, &line, &column);

        m_parse_error = utils::format_string(_X("JSON parsing exception: %s [offset %zu: line %d, column %d]"),
            get_parse_error_message(result.error),
            offset, line, column
        );
        return false;
    }

    if (m_root->type != json_type_object)
    {
        m_parse_error = _X("Expected a JSON object");
        return false;
    }

    return true;
}

bool json_parser_t::parse_fully_trusted_file(const pal::string_t& path)
{
    // This code assumes that the caller has checked that the file `path` exists
    // either within the bundle, or as a real file on disk. It also assumes
    // that the contents of the target file are fully trusted; that is, that no
    // portion of its contents has been provided by a hostile agent.

    assert(m_data == nullptr);
    assert(m_bundle_location == nullptr);

    if (bundle::info_t::is_single_file_bundle())
    {
        // The mapping cannot be immediately released; it will be unmapped by the json_parser destructor.
        m_data = bundle::info_t::config_t::map(path, m_bundle_location);

        if (m_data != nullptr)
        {
            m_size = (size_t)m_bundle_location->size;
        }
    }

    if (m_data == nullptr)
    {
        m_data = (char*)pal::mmap_read(path, &m_size);

        if (m_data == nullptr)
        {
            trace::error(_X("Cannot use file stream for [%s]: %s"), path.c_str(), pal::strerror(errno).c_str());
            return false;
        }
    }

    char *data = m_data;
    size_t size = m_size;

    // Skip over UTF-8 BOM, if present
    if (size >= 3 && static_cast<unsigned char>(data[0]) == 0xEF && static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF)
    {
        size -= 3;
        data += 3;
    }

    return parse_fully_trusted_raw_data(data, size, path);
}

json_parser_t::~json_parser_t()
{
    ::free(m_root);
#ifdef _WIN32
    ::free(m_wide_strings);
#endif

    if (m_data != nullptr)
    {
        if (m_bundle_location != nullptr)
        {
            bundle::info_t::config_t::unmap(m_data, m_bundle_location);
        }
        else
        {
            pal::munmap((void*)m_data, m_size);
        }
    }
}
