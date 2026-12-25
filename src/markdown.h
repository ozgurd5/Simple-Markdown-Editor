#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// A Markdown text, taken apart into the blocks the preview draws one under the other.

enum SpanStyle : uint16_t { Bold = 1, Italic = 2, Mono = 4, Strike = 8, Small = 16 };
constexpr int kInkShift = 8;  // above the styles: the CodeInk of a part of a code block

struct Span {
    uint32_t start, size;   // in the piece's text
    uint16_t style;
    int link;               // index into Doc::links, -1 for none
    bool operator==(const Span&) const = default;
};

struct Picture {
    uint32_t at;            // the place of its U+FFFC in the piece's text
    int width, height;      // as the HTML asks for, 0 when it does not
    std::wstring source;
    std::wstring alt;
    bool operator==(const Picture&) const = default;
};

// A run of text that is laid out as one: a paragraph, a heading, a part of a code block, a cell of a table.
struct Piece {
    std::wstring text;
    std::vector<Span> spans;
    std::vector<Picture> pictures;
    uint32_t at = 0;        // where it starts in the text of the whole preview, which selecting and finding count in
    bool operator==(const Piece& o) const { return text == o.text && spans == o.spans && pictures == o.pictures; }
};

enum class Tone : uint8_t { Quote, Note, Tip, Important, Warning, Caution };

struct Bar {                // the line at the side of a quote
    float x;                // in em
    Tone tone;
    int id;                 // the same for all blocks of one quote
    bool operator==(const Bar& o) const { return x == o.x && tone == o.tone; }
};

enum class Kind : uint8_t { Text, Code, Row, Rule };
enum class Marker : uint8_t { None, Bullet, Number, Open, Done };

struct Block {
    Kind kind = Kind::Text;
    uint8_t heading = 0;            // 1 to 6, 0 when it is none
    bool first = true, last = true; // of the code block or table it is a part of
    bool goesOn = false;            // the text of the block above goes on here, without a line's end between them
    bool title = false;             // the first line of a note or a warning; the row above a table's body
    Marker marker = Marker::None;
    Tone tone = Tone::Quote;        // for a title
    float indent = 0, gap = 0;      // in em: from the left, and above
    float sign = 0;                 // in em: where the text of its list item starts, left of which the marker stands
    int number = 0;
    int table = -1;                 // index into Doc::tables
    int line = 0;                   // where it starts in the source
    uint32_t task = 0;              // of a task: where the sign between its brackets is, in bytes of the source
    std::vector<Bar> bars;
    std::vector<Piece> pieces;      // one, or the cells of a row, or none for a rule

    bool looksLike(const Block& o) const;  // the same but for its place in the source
};

struct Table {
    enum Align : uint8_t { Left, Center, Right };
    std::vector<Align> columns;
    int firstRow = 0, rows = 0;     // its blocks
};

struct Anchor {
    std::wstring name;
    int block;
};

struct Doc {
    std::vector<Block> blocks;
    std::vector<Table> tables;
    std::vector<std::wstring> links;
    std::vector<Anchor> anchors;    // the headings, by the names links use for them
    uint32_t size = 0;              // of the text of the whole preview
    int lines = 0;                  // of the source
};

Doc parseMarkdown(std::string_view source);

struct Heading {
    std::wstring text;
    int level, line;
};
std::vector<Heading> headingsOf(const Doc& doc);
// The same for a text of which nothing else is wanted, in a part of the time. It can run beside everything else.
std::vector<Heading> readHeadings(std::string_view source);
