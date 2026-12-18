// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#include <json_parser.h>
#include "utils.h"
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include <yyjson/yyjson.h>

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

// Replaces // and /* */ comments with spaces, keeping line breaks, so the parser
// doesn't need to support them and error offsets still match the input. An
// unterminated block comment is left in place for the parser to reject.
void blank_comments(char* data, size_t size)
{
    char* end = data + size;
    for (char* p = data; p < end; p++)
    {
        if (*p == '"')
        {
            // Skip to the closing quote, which is not preceded by an odd number of backslashes.
            for (;;)
            {
                p = static_cast<char*>(::memchr(p + 1, '"', end - (p + 1)));
                if (p == nullptr)
                    return;

                size_t backslashes = 0;
                while (p[-1 - static_cast<ptrdiff_t>(backslashes)] == '\\')
                    backslashes++;

                if (backslashes % 2 == 0)
                    break;
            }
        }
        else if (*p == '/' && p + 1 < end && p[1] == '/')
        {
            for (; p < end && *p != '\n'; p++)
                *p = ' ';
            p--;
        }
        else if (*p == '/' && p + 1 < end && p[1] == '*')
        {
            char* close = p + 2;
            while (close + 1 < end && !(close[0] == '*' && close[1] == '/'))
                close++;

            if (close + 1 >= end)
                return;

            for (; p <= close + 1; p++)
            {
                if (*p != '\n')
                    *p = ' ';
            }
            p--;
        }
    }
}

pal::string_t to_pal_string(const char* str)
{
    pal::string_t result;
#ifdef _WIN32
    pal::clr_palstring(str, &result);
#else
    result.assign(str);
#endif
    return result;
}

void write_string(const yyjson_val* str, std::string& out)
{
    static const char hex[] = "0123456789abcdef";

    const char* s = yyjson_get_str(str);
    size_t length = yyjson_get_len(str);
    out.push_back('"');
    for (size_t i = 0; i < length; i++)
    {
        unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c)
        {
        case '"': out.append("\\\""); break;
        case '\\': out.append("\\\\"); break;
        case '\b': out.append("\\b"); break;
        case '\f': out.append("\\f"); break;
        case '\n': out.append("\\n"); break;
        case '\r': out.append("\\r"); break;
        case '\t': out.append("\\t"); break;
        default:
            if (c < 0x20)
            {
                out.append("\\u00");
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 0xf]);
            }
            else
            {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

void write_value(const yyjson_val* value, std::string& out)
{
    switch (yyjson_get_type(value))
    {
    case YYJSON_TYPE_NULL:
        out.append("null");
        break;
    case YYJSON_TYPE_BOOL:
        out.append(yyjson_is_true(value) ? "true" : "false");
        break;
    case YYJSON_TYPE_RAW:
        out.append(yyjson_get_raw(value), yyjson_get_len(value));
        break;
    case YYJSON_TYPE_STR:
        write_string(value, out);
        break;
    case YYJSON_TYPE_ARR:
    {
        out.push_back('[');
        const yyjson_val* element = unsafe_yyjson_get_first(value);
        for (size_t i = 0, count = yyjson_arr_size(value); i < count; i++, element = unsafe_yyjson_get_next(element))
        {
            if (i != 0)
                out.push_back(',');

            write_value(element, out);
        }
        out.push_back(']');
        break;
    }
    case YYJSON_TYPE_OBJ:
    {
        out.push_back('{');
        const yyjson_val* key = unsafe_yyjson_get_first(value);
        for (size_t i = 0, count = yyjson_obj_size(value); i < count; i++, key = unsafe_yyjson_get_next(key + 1))
        {
            if (i != 0)
                out.push_back(',');

            write_string(key, out);
            out.push_back(':');
            write_value(key + 1, out);
        }
        out.push_back('}');
        break;
    }
    default:
        break;
    }
}

} // empty namespace

const pal::char_t* json_node_t::member_t::name() const
{
    return m_parser->get_string(m_key);
}

json_node_t json_node_t::member_t::value() const
{
    return json_node_t(m_key + 1, m_parser);
}

json_node_t::member_iterator_t& json_node_t::member_iterator_t::operator++()
{
    m_key = unsafe_yyjson_get_next(m_key + 1);
    m_remaining--;
    return *this;
}

json_node_t::element_iterator_t& json_node_t::element_iterator_t::operator++()
{
    m_value = unsafe_yyjson_get_next(m_value);
    m_remaining--;
    return *this;
}

bool json_node_t::is_null() const
{
    return yyjson_is_null(m_value);
}

bool json_node_t::is_bool() const
{
    return yyjson_is_bool(m_value);
}

bool json_node_t::is_string() const
{
    return yyjson_is_str(m_value);
}

bool json_node_t::is_object() const
{
    return yyjson_is_obj(m_value);
}

bool json_node_t::is_array() const
{
    return yyjson_is_arr(m_value);
}

bool json_node_t::get_bool() const
{
    return yyjson_is_true(m_value);
}

const pal::char_t* json_node_t::get_string() const
{
    if (!is_string())
        return _X("");

    return m_parser->get_string(m_value);
}

json_node_t json_node_t::operator[](const pal::char_t* name) const
{
#ifdef _WIN32
    for (const member_t& member : members())
    {
        if (pal::strcmp(member.name(), name) == 0)
            return member.value();
    }

    return json_node_t(nullptr, m_parser);
#else
    return json_node_t(yyjson_obj_getn(m_value, name, pal::strlen(name)), m_parser);
#endif
}

size_t json_node_t::size() const
{
    if (is_object())
        return yyjson_obj_size(m_value);

    if (is_array())
        return yyjson_arr_size(m_value);

    return 0;
}

json_node_t::range_t<json_node_t::member_iterator_t> json_node_t::members() const
{
    if (!is_object())
        return range_t<member_iterator_t>(member_iterator_t(nullptr, 0, m_parser), member_iterator_t(nullptr, 0, m_parser));

    return range_t<member_iterator_t>(
        member_iterator_t(unsafe_yyjson_get_first(m_value), yyjson_obj_size(m_value), m_parser),
        member_iterator_t(nullptr, 0, m_parser));
}

json_node_t::range_t<json_node_t::element_iterator_t> json_node_t::elements() const
{
    if (!is_array())
        return range_t<element_iterator_t>(element_iterator_t(nullptr, 0, m_parser), element_iterator_t(nullptr, 0, m_parser));

    return range_t<element_iterator_t>(
        element_iterator_t(unsafe_yyjson_get_first(m_value), yyjson_arr_size(m_value), m_parser),
        element_iterator_t(nullptr, 0, m_parser));
}

pal::string_t json_node_t::to_string() const
{
    if (m_value == nullptr)
        return pal::string_t();

    std::string text;
    write_value(m_value, text);
    return to_pal_string(text.c_str());
}

json_node_t json_parser_t::document() const
{
    return json_node_t(yyjson_doc_get_root(m_document), this);
}

const pal::char_t* json_parser_t::get_string(const yyjson_val* str) const
{
#ifdef _WIN32
    const char* utf8 = yyjson_get_str(str);
    size_t length = yyjson_get_len(str);
    const char* pool = m_buffer;
    assert(utf8 >= pool && utf8 + length < pool + m_wide_strings_size);

    if (m_wide_strings == nullptr)
    {
        m_wide_strings = static_cast<pal::char_t*>(::calloc(m_wide_strings_size, sizeof(pal::char_t)));
        if (m_wide_strings == nullptr)
            return _X("");
    }

    pal::char_t* wide = m_wide_strings + (utf8 - pool);
    if (length != 0 && wide[0] == _X('\0'))
    {
        ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(length), wide, static_cast<int>(length));
    }

    return wide;
#else
    return yyjson_get_str(str);
#endif
}

bool json_parser_t::parse_fully_trusted_raw_data(const char* data, size_t size, const pal::string_t& context)
{
    // This code assumes that the provided data is fully trusted; that is, that no portion
    // of it has been provided by a hostile agent.

    assert(data != nullptr);
    assert(m_document == nullptr);

    // The host never reads numbers, so they are left as raw text.
    constexpr yyjson_read_flag flags = YYJSON_READ_INSITU
        | YYJSON_READ_STOP_WHEN_DONE
        | YYJSON_READ_NUMBER_AS_RAW;

    // In-situ parsing needs a writable, padded buffer. The input data is always expected
    // to be UTF-8 encoded.
    m_buffer = static_cast<char*>(::malloc(size + YYJSON_PADDING_SIZE));
    if (m_buffer == nullptr)
    {
        m_parse_error = _X("JSON parsing exception: out of memory");
        return false;
    }

    ::memcpy(m_buffer, data, size);
    ::memset(m_buffer + size, 0, YYJSON_PADDING_SIZE);
    blank_comments(m_buffer, size);

    yyjson_read_err error;
    m_document = yyjson_read_opts(m_buffer, size, flags, nullptr, &error);
    if (m_document == nullptr)
    {
        int line, column;
        size_t offset = error.pos;

        get_line_column_from_offset(data, size, offset, &line, &column);

        m_parse_error = utils::format_string(_X("JSON parsing exception: %s [offset %zu: line %d, column %d]"),
            to_pal_string(error.msg).c_str(),
            offset, line, column
        );
        return false;
    }

#ifdef _WIN32
    m_wide_strings_size = size + 1;
#endif

    if (!yyjson_is_obj(yyjson_doc_get_root(m_document)))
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
    yyjson_doc_free(m_document);
    ::free(m_buffer);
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
