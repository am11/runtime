// Licensed to the .NET Foundation under one or more agreements.
// The .NET Foundation licenses this file to you under the MIT license.

#ifndef __JSON_PARSER_H__
#define __JSON_PARSER_H__

#include "pal.h"
#include "bundle/info.h"

struct json_value_s;
struct json_string_s;
struct json_object_element_s;
struct json_array_element_s;

class json_parser_t;

// Read-only view of a value in a document owned by a json_parser_t.
// A value looked up by name that is not present does not exist; accessors
// on it, or on a value of a different type, return false, "" or nothing.
class json_node_t
{
public:
    class member_t
    {
    public:
        member_t(const json_object_element_s* element, const json_parser_t* parser)
            : m_element(element), m_parser(parser) {}

        const pal::char_t* name() const;
        json_node_t value() const;

    private:
        const json_object_element_s* m_element;
        const json_parser_t* m_parser;
    };

    class member_iterator_t
    {
    public:
        member_iterator_t(const json_object_element_s* element, const json_parser_t* parser)
            : m_element(element), m_parser(parser) {}

        member_t operator*() const { return member_t(m_element, m_parser); }
        member_iterator_t& operator++();
        bool operator!=(const member_iterator_t& other) const { return m_element != other.m_element; }

    private:
        const json_object_element_s* m_element;
        const json_parser_t* m_parser;
    };

    class element_iterator_t
    {
    public:
        element_iterator_t(const json_array_element_s* element, const json_parser_t* parser)
            : m_element(element), m_parser(parser) {}

        json_node_t operator*() const;
        element_iterator_t& operator++();
        bool operator!=(const element_iterator_t& other) const { return m_element != other.m_element; }

    private:
        const json_array_element_s* m_element;
        const json_parser_t* m_parser;
    };

    template<typename iterator_t>
    class range_t
    {
    public:
        range_t(iterator_t begin, iterator_t end) : m_begin(begin), m_end(end) {}
        iterator_t begin() const { return m_begin; }
        iterator_t end() const { return m_end; }

    private:
        iterator_t m_begin;
        iterator_t m_end;
    };

    json_node_t(const json_value_s* value, const json_parser_t* parser)
        : m_value(value), m_parser(parser) {}

    bool exists() const { return m_value != nullptr; }
    bool is_null() const;
    bool is_bool() const;
    bool is_string() const;
    bool is_object() const;
    bool is_array() const;

    bool get_bool() const;
    const pal::char_t* get_string() const;

    // First member with the given name.
    json_node_t operator[](const pal::char_t* name) const;

    // Number of members of an object or elements of an array.
    size_t size() const;
    range_t<member_iterator_t> members() const;
    range_t<element_iterator_t> elements() const;

    // Minified JSON text of the value.
    pal::string_t to_string() const;

private:
    const json_value_s* m_value;
    const json_parser_t* m_parser;
};

class json_parser_t {
    public:
        json_node_t document() const { return json_node_t(m_root, this); }
        const pal::string_t& get_error_message() const { return m_parse_error; }

        bool parse_fully_trusted_raw_data(const char* data, size_t size, const pal::string_t& context);
        bool parse_fully_trusted_file(const pal::string_t& path);

        json_parser_t()
            : m_data(nullptr)
            , m_bundle_location(nullptr)
            , m_root(nullptr)
            , m_root_size(0)
#ifdef _WIN32
            , m_wide_strings(nullptr)
#endif
            {}

        ~json_parser_t();

        json_parser_t(const json_parser_t&) = delete;
        json_parser_t& operator=(const json_parser_t&) = delete;

        const pal::char_t* get_string(const json_string_s* str) const;

    private:
        char* m_data; // The memory mapped bytes of the file
        size_t m_size; // Size of the mapped memory

        // If a json file is parsed from a single-file bundle, the following fields represents
        // the location of this json file within the bundle.
        const bundle::location_t* m_bundle_location;

        // The parsed document; a single allocation holding all values and UTF-8 strings.
        json_value_s* m_root;
        size_t m_root_size;

#ifdef _WIN32
        // UTF-16 copies of the strings in m_root, converted on first use. A string at
        // byte offset N in m_root is stored at element N, which always fits as a UTF-8
        // string never has fewer code units than its UTF-16 form.
        mutable pal::char_t* m_wide_strings;
#endif

        // Error message from parsing
        pal::string_t m_parse_error;
};

#endif // __JSON_PARSER_H__
