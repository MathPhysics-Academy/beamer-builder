// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:views
//
// Third reading layer: what is inside a frame. A view names the title, the
// blocks and when each block appears, all as byte ranges in the file. The
// lossless tree is not changed; the view is derived from it.
//
// What a construct is, and how its arguments are written, comes from the
// catalog. Anything the catalog does not know stays `raw` or part of a
// paragraph: kept, never guessed.
export module deck.beamer:views;

import std;
import deck.core;
import :tokens;
import :syntax;
import :catalog;

namespace deck::beamer
{

constexpr std::size_t npos = std::string_view::npos;

/// A listing's lines and options. Its lines are the whole lines between
/// `\begin{…}` with its options and `\end{…}`, each with its newline;
/// verbatim's may also share the `\begin` and `\end` lines.
struct ListingLines
{
  Span lines;
  std::optional<Span> options;
};

/// The lines of listing `name` whose arguments begin at `from` and whose
/// `\end` is at `end`. Nothing when it is not a listing, or when code shares
/// a line with `\begin` or `\end` in anything but verbatim.
[[nodiscard]] std::optional<ListingLines> listing_lines(std::string_view bytes, std::string_view name, std::size_t from,
                                                        std::size_t end)
{
  const bool optional = takes_listing_options(name);
  if (!optional && name != "verbatim" && name != "verbatim*")
    return std::nullopt;
  ListingLines out;
  std::size_t p = from;
  auto spaces = [&] {
    while (p < end && (bytes[p] == ' ' || bytes[p] == '\t'))
      ++p;
  };
  if (optional)
    spaces();
  if (optional && p < end && bytes[p] == '[')
  {
    out.options = nested_group_at(bytes, p, end, '[', ']');
    if (!out.options)
      return std::nullopt;
    spaces();
  }
  // minted names its language: \begin{minted}[options]{language}.
  if (name == "minted" && !nested_group_at(bytes, p, end, '{', '}'))
    return std::nullopt;
  // verbatim prints code on the \begin line and before \end too, as in
  // `\begin{verbatim}    \section{A}\end{verbatim}`. The others drop what
  // follows \begin on its line, so their code is whole lines.
  const std::size_t args_end = p;
  spaces();
  std::size_t first = args_end;
  if (p < end && bytes[p] == '\n')
    first = p + 1;
  else if (p + 1 < end && bytes[p] == '\r' && bytes[p + 1] == '\n')
    first = p + 2;
  else if (optional)
    return std::nullopt;
  // Back from \end: only spaces on its line, which are not shown.
  std::size_t q = end;
  while (q > first && (bytes[q - 1] == ' ' || bytes[q - 1] == '\t'))
    --q;
  if (q != first && bytes[q - 1] != '\n')
  {
    if (optional)
      return std::nullopt;
    q = end;
  }
  out.lines = {first, q};
  return out;
}

/// The slides one overlay specification stands for, worked out in the
/// order the frame's source is written.
struct Resolved
{
  std::vector<SlideRange> ranges;
  bool ok{false};
};

struct OverlayScan
{
  /// Keyed by the position of `<` for a written specification, and by the
  /// position of the control word for `\pause` and for an `\item` that
  /// inherits its list's default.
  std::unordered_map<std::size_t, Resolved> at;
  /// False when something in the frame cannot be worked out.
  bool known{true};
  int slides{1};
};

/// Commands that make slides in ways this reader does not model.
constexpr bool makes_slides_unmodelled(std::string_view name)
{
  constexpr std::array names{
    std::string_view{"multiinclude"},
    std::string_view{"animatevalue"},
    std::string_view{"includeslide"},
    std::string_view{"beamerdefaultoverlayspecification"},
    std::string_view{"resetcounteronoverlays"},
    std::string_view{"resetcountonoverlays"},
    std::string_view{"againframe"},
    std::string_view{"framezoom"},
  };
  return std::ranges::contains(names, name);
}

/// The catalog's entry for `\begin{name}`. The deck's own `theorems` are
/// read as Beamer's `theorem`.
[[nodiscard]] const Entry* environment_entry(std::string_view name, std::span<const std::string> theorems)
{
  if (const Entry* e = find_environment(name))
    return e;
  if (std::ranges::contains(theorems, name))
    return find_environment("theorem");
  return nullptr;
}

/// A list's default overlay (`\begin{itemize}[<+->]`), in force until
/// `until`.
struct ListDefault
{
  std::size_t until{};
  std::optional<OverlaySpec> spec;
};

/// A frame body being walked once, in source order, to work out every
/// overlay specification. Beamer keeps one step counter per frame: `+`
/// reads it and then advances it, and `\pause` advances it.
struct OverlayScanner
{
  const Scan& s;
  Span body;
  std::span<const std::string> theorems;
  OverlayScan out{};
  int step{1};
  bool math{false};
  std::vector<ListDefault> defaults{};

  void record(std::size_t key, const std::optional<OverlaySpec>& spec)
  {
    Resolved r;
    if (spec)
    {
      if (auto ranges = resolve(*spec, step))
      {
        r.ranges = std::move(*ranges);
        r.ok = true;
        out.slides = std::max(out.slides, last_mentioned(r.ranges));
        if (spec->uses_plus())
          ++step;
      }
    }
    if (!r.ok)
      out.known = false;
    out.at.emplace(key, std::move(r));
  }

  void written(Span whole) { record(whole.begin, parse_overlay_spec(text(inner(whole), s.bytes))); }

  /// Record every `<…>` argument a signature allows.
  void specs_of(const Args& args, std::string_view signature)
  {
    std::size_t slot = 0;
    for (const char kind : signature)
    {
      if (kind == '*')
        continue;
      if (slot >= Args::max)
        break;
      if (const std::optional<Span>& spec = args.at[slot]; kind == '<' && spec)
        written(*spec);
      ++slot;
    }
  }

  /// `$` in ordinary text goes into or out of math.
  void text_math(const Node& tok)
  {
    const std::size_t from = std::max(tok.span.begin, body.begin);
    const std::size_t to = std::min(tok.span.end, body.end);
    for (std::size_t q = from; q < to; ++q)
      if (s.bytes[q] == '$')
        math = !math;
  }

  /// `\(`, `\[`, `\)` and `\]` go into or out of math.
  void symbol_math(std::size_t i)
  {
    const std::string_view sym = s.word(i);
    if (sym == "\\(" || sym == "\\[")
      math = true;
    if (sym == "\\)" || sym == "\\]")
      math = false;
  }

  /// A list's written default overlay, `[<…>]`, in force to its `\end`.
  void list_default(const EnvMark& mark, Span options)
  {
    const Span list = trim(inner(options), s.bytes);
    const std::string_view written_default = text(list, s.bytes);
    if (written_default.size() < 2 || written_default.front() != '<' || written_default.back() != '>')
      return;
    const auto close = match_end(s, mark, body.end);
    ListDefault d;
    d.until = close ? s.toks[close->end_token].span.begin : body.end;
    d.spec = parse_overlay_spec(written_default.substr(1, written_default.size() - 2));
    defaults.push_back(std::move(d));
  }

  /// `\begin{…}` or `\end{…}` at token `i`: display math, and an
  /// environment's overlays and a list's default.
  void environment(std::size_t i)
  {
    const auto mark = env_mark(s.toks, i, s.bytes);
    if (!mark)
      return;
    const Entry* entry = environment_entry(mark->name, theorems);
    const bool is_math = entry && entry->role == Role::display_math;
    if (!mark->begin)
    {
      if (is_math)
        math = false;
      return;
    }
    if (is_math)
      math = true;
    const std::size_t args_from = s.toks[mark->next - 1].span.end;
    const std::string_view signature = entry ? entry->signature : "<";
    const Args args = arguments(s, args_from, body.end, signature);
    specs_of(args, signature);
    if (const std::optional<Span>& options = args.at[0]; entry && entry->role == Role::list && options)
      list_default(*mark, *options);
  }

  /// `\pause`, or `\pause[n]`, which sets the step.
  void pause(const Node& tok)
  {
    const Args args = arguments(s, tok.span.end, body.end, "[");
    if (const std::optional<Span>& n = args.at[0])
    {
      const auto set = parse_overlay_spec(text(inner(*n), s.bytes));
      const std::optional<OverlaySpec::Point> only =
        set && set->terms.size() == 1 && !set->terms[0].range ? set->terms[0].from : std::nullopt;
      if (only && !only->plus)
        step = only->number;
      else
        out.known = false;
    }
    else
    {
      ++step;
    }
    out.slides = std::max(out.slides, step);
    Resolved r;
    r.ranges.push_back(SlideRange{step, std::nullopt});
    r.ok = true;
    out.at.emplace(tok.span.begin, std::move(r));
  }

  /// `\item<…>`, or an `\item` that takes its list's default.
  void item(const Node& tok)
  {
    const Args args = arguments(s, tok.span.end, body.end, "<[");
    if (const std::optional<Span>& spec = args.at[0])
      written(*spec);
    else if (!defaults.empty())
      record(tok.span.begin, defaults.back().spec);
  }

  /// Any other command, its control word ending at `after`.
  void command(std::string_view name, std::size_t after)
  {
    if (makes_slides_unmodelled(name))
      out.known = false;

    if (const Entry* entry = find_command(name))
    {
      if (entry->signature.contains('<'))
        specs_of(arguments(s, after, body.end, entry->signature), entry->signature);
    }
    else if (!math)
    {
      // Any other command directly followed by <…>, e.g. \textbf<2>{…}.
      if (const auto whole = overlay_at(s, after, body.end))
        written(*whole);
    }
  }

  void token(std::size_t i)
  {
    const Node& tok = s.toks[i];
    while (!defaults.empty() && tok.span.begin >= defaults.back().until)
      defaults.pop_back();

    if (is(tok, TokenKind::text))
      text_math(tok);
    else if (is(tok, TokenKind::control_symbol))
      symbol_math(i);
    else if (is(tok, TokenKind::control_word))
      control_word(i);
  }

  void control_word(std::size_t i)
  {
    const Node& tok = s.toks[i];
    const std::string_view name = s.word(i).substr(1);
    if (name == "begin" || name == "end")
      environment(i);
    else if (name == "pause")
      pause(tok);
    else if (name == "item")
      item(tok);
    else
      command(name, tok.span.end);
  }
};

/// Walk a frame body once, in source order, and work out every overlay
/// specification.
OverlayScan scan_overlays(const Scan& s, Span body, std::span<const std::string> theorems)
{
  OverlayScanner scanner{s, body, theorems};
  for (std::size_t i = s.at(body.begin); i < s.toks.size() && s.toks[i].span.begin < body.end; ++i)
    scanner.token(i);
  return std::move(scanner.out);
}

struct Parser
{
  Scan s;
  const OverlayScan& overlays;
  FrameView& view;

  [[nodiscard]] Overlay overlay(OverlayForm form, Span whole_spec, Span command) const
  {
    Overlay o = recorded(form, whole_spec.begin);
    o.form = form;
    o.spec = inner(whole_spec);
    o.command = command;
    return o;
  }

  /// The overlay recorded for a control word: a `\pause`, or an `\item`
  /// that takes its list's default.
  [[nodiscard]] Overlay recorded(OverlayForm form, std::size_t key) const
  {
    Overlay o;
    const auto it = overlays.at.find(key);
    if (it == overlays.at.end())
      return o;
    o.form = form;
    if (it->second.ok)
    {
      o.ranges = it->second.ranges;
      o.evaluated = true;
    }
    return o;
  }

  [[nodiscard]] static Span command_name(const Node& tok) { return {tok.span.begin + 1, tok.span.end}; }

  /// Move `e` back over trailing spaces, line ends and whole comments.
  [[nodiscard]] std::size_t trim_back(std::size_t b, std::size_t e) const
  {
    while (e > b)
    {
      const std::size_t i = s.at(e - 1);
      if (i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      if (is(tok, TokenKind::comment))
      {
        if (tok.span.begin < b)
          break;
        e = tok.span.begin;
        continue;
      }
      if (!is(tok, TokenKind::text))
        break;
      const std::size_t floor = std::max(b, tok.span.begin);
      while (e > floor && is_space(s.bytes[e - 1]))
        --e;
      if (e > floor || floor == b)
        break;
    }
    return e;
  }

  /// Move `p` forward over spaces and line ends in ordinary text.
  [[nodiscard]] std::size_t skip_blank(std::size_t p, std::size_t e) const
  {
    while (p < e)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size() || !is(s.toks[i], TokenKind::text))
        break;
      const std::size_t stop = std::min(s.toks[i].span.end, e);
      while (p < stop && is_space(s.bytes[p]))
        ++p;
      if (p < stop)
        break;
    }
    return p;
  }

  /// Whether [b, e) holds something that cannot sit inside a paragraph.
  [[nodiscard]] bool block_level(std::size_t b, std::size_t e) const
  {
    std::size_t p = b;
    while (p < e)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      if (is(tok, TokenKind::begin_group))
      {
        if (const auto g = group_at(s, p, e))
        {
          p = g->end;
          continue;
        }
      }
      else if (is(tok, TokenKind::control_symbol))
      {
        if (s.word(i) == "\\[")
          return true;
      }
      else if (is(tok, TokenKind::control_word))
      {
        const std::string_view name = s.word(i).substr(1);
        if (name == "begin" && env_mark(s.toks, i, s.bytes))
          return true;
        if (name == "item")
          return true;
        if (const Entry* entry = find_command(name))
        {
          const Role r = entry->role;
          if (r == Role::image || r == Role::generated || r == Role::pause || r == Role::frame_title ||
              r == Role::frame_subtitle)
            return true;
        }
      }
      p = std::min(tok.span.end, e);
    }
    return false;
  }

  /// An environment, already matched to its \end.
  struct Env
  {
    std::size_t begin{};     // the \begin control word
    std::size_t args_from{}; // just after \begin{name}
    std::size_t body_end{};  // the \end control word
    std::size_t end{};       // just after \end{name}
    Span name;
    Span end_name;
    const Entry* entry{nullptr};
  };

  /// The first argument of `kind` in `signature` that is written.
  [[nodiscard]] static std::optional<Span> first_of(const Args& args, std::string_view signature, char kind)
  {
    std::size_t slot = 0;
    for (const char c : signature)
    {
      if (c == '*')
        continue;
      if (slot >= Args::max)
        break;
      if (c == kind && args.at[slot])
        return args.at[slot];
      ++slot;
    }
    return std::nullopt;
  }

  /// An environment the catalog does not know. A listing: its lines are its
  /// text, edited as written. Anything else is kept raw.
  void listing_or_raw(Block& b, const Env& env) const
  {
    if (const auto l = listing_lines(s.bytes, text(env.name, s.bytes), env.args_from, env.body_end))
    {
      b.kind = BlockKind::listing;
      b.content = l->lines;
      b.options = l->options;
      return;
    }
    b.kind = BlockKind::raw;
    b.content = trim({env.args_from, env.body_end}, s.bytes);
  }

  /// What an environment is, by its role, and what is inside it; its body
  /// begins at `body`.
  void environment_contents(Block& b, const Env& env, const Args& args, std::size_t body)
  {
    const Role role = env.entry ? env.entry->role : Role::none;
    const std::string_view signature = env.entry ? env.entry->signature : "";
    auto first = [&](char kind) { return first_of(args, signature, kind); };
    switch (role)
    {
      case Role::list:
        b.kind = BlockKind::list;
        if (const auto opt = first('['))
          b.options = inner(*opt);
        b.children = items(body, env.body_end);
        break;
      case Role::block:
        b.kind = BlockKind::block;
        if (const auto title = first('{'))
          b.label = inner(*title);
        else if (const auto optional_title = first('['))
          b.label = inner(*optional_title);
        b.children = blocks(body, env.body_end);
        break;
      case Role::columns:
        b.kind = BlockKind::columns;
        if (const auto opt = first('['))
          b.options = inner(*opt);
        b.children = columns(body, env.body_end);
        break;
      case Role::column:
        b.kind = BlockKind::column;
        if (const auto width = first('{'))
          b.label = inner(*width);
        if (const auto opt = first('['))
          b.options = inner(*opt);
        b.children = blocks(body, env.body_end);
        break;
      case Role::display_math:
        b.kind = BlockKind::math;
        break;
      case Role::tabular:
        b.kind = BlockKind::table;
        if (const auto opt = first('['))
          b.options = inner(*opt);
        b.rows = cells(b.content.begin, b.content.end);
        break;
      case Role::container:
        b.kind = BlockKind::container;
        b.children = blocks(body, env.body_end);
        break;
      default:
        listing_or_raw(b, env);
        break;
    }
  }

  [[nodiscard]] Block environment(const Env& env)
  {
    Block b;
    b.span = {env.begin, env.end};
    b.name = env.name;
    b.end_name = env.end_name;
    const std::string_view signature = env.entry ? env.entry->signature : "";
    const Args args = arguments(s, env.args_from, env.body_end, signature);
    b.content = trim({args.end, env.body_end}, s.bytes);
    // The first <…> in the signature is the environment's overlay.
    if (const auto spec = first_of(args, signature, '<'))
      b.overlay = overlay(OverlayForm::on_environment, *spec, env.name);
    environment_contents(b, env, args, args.end);
    return b;
  }

  /// Move `p` past spaces, comments, and the rules and spacing between a
  /// table's rows, such as `\hline`, `\midrule` and `\rowcolor{…}`.
  [[nodiscard]] std::size_t skip_rules(std::size_t p, std::size_t e) const
  {
    while (p < e)
    {
      p = skip_blank(p, e);
      const std::size_t i = s.at(p);
      if (p >= e || i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      if (is(tok, TokenKind::comment))
      {
        p = tok.span.end;
        continue;
      }
      if (!is(tok, TokenKind::control_word))
        break;
      const std::string_view name = s.word(i).substr(1);
      static constexpr std::array<std::pair<std::string_view, std::string_view>, 15> rules{{
        {"hline", ""},
        {"hdashline", ""},
        {"cline", "{"},
        {"cdashline", "{"},
        {"toprule", "["},
        {"midrule", "["},
        {"bottomrule", "["},
        {"cmidrule", "["},
        {"morecmidrules", ""},
        {"addlinespace", "["},
        {"specialrule", "{{{"},
        {"hhline", "{"},
        {"noalign", "{"},
        {"rowcolor", "[{"},
        {"arrayrulecolor", "[{"},
      }};
      const auto rule = std::ranges::find(rules, name, &std::pair<std::string_view, std::string_view>::first);
      if (rule == rules.end())
        break;
      std::size_t after = arguments(s, tok.span.end, e, rule->second).end;
      if (name == "cmidrule")
      {
        // \cmidrule[width](trim){a-b}
        if (const auto q = skip_space(s, after, e); q && s.bytes[*q] == '(' && s.literal(*q))
        {
          std::size_t close = *q;
          while (close < e && s.bytes[close] != ')')
            ++close;
          after = std::min(close + 1, e);
        }
        after = arguments(s, after, e, "{").end;
      }
      p = after;
    }
    return std::min(p, e);
  }

  /// The cell [b, e) of a table: its content, and `\multicolumn{n}{spec}{text}`
  /// when that is all there is in it.
  [[nodiscard]] Cell cell(std::size_t b, std::size_t e) const
  {
    Cell c;
    c.content = {b, std::max(b, trim_back(b, e))};
    const std::size_t i = s.at(b);
    if (c.content.empty() || i >= s.toks.size() || s.toks[i].span.begin != b ||
        !is(s.toks[i], TokenKind::control_word) || s.word(i) != "\\multicolumn")
      return c;
    const Args args = arguments(s, s.toks[i].span.end, c.content.end, "{{{");
    const std::optional<Span>& spanned = args.at[0];
    const std::optional<Span>& content = args.at[2];
    int n = 0;
    if (args.ok && args.end == c.content.end && spanned && content)
    {
      const std::string_view count = text(trim(inner(*spanned), s.bytes), s.bytes);
      const auto [ptr, ec] = std::from_chars(count.data(), count.data() + count.size(), n);
      if (ec == std::errc{} && ptr == count.data() + count.size() && n >= 1)
      {
        c.content = trim(inner(*content), s.bytes);
        c.columns = n;
      }
    }
    return c;
  }

  /// A table's rows being cut into cells.
  struct TableCut
  {
    std::vector<std::vector<Cell>> rows{};
    std::vector<Cell> row{};
    std::size_t cell_begin{0};
  };

  void close_cell(TableCut& t, std::size_t e) const { t.row.push_back(cell(std::min(t.cell_begin, e), e)); }

  /// End the row at `at` with `\\` (or `\tabularnewline`), which ends at
  /// `after`. Gives where the next cell begins.
  std::size_t close_row(TableCut& t, std::size_t at, std::size_t after, std::size_t end) const
  {
    close_cell(t, at);
    t.rows.push_back(std::move(t.row));
    t.row.clear();
    // \\*[length]
    if (after < end && s.bytes[after] == '*' && s.literal(after))
      ++after;
    if (const auto q = skip_space(s, after, end))
      if (const auto b = bracket_at(s, *q, end))
        after = b->end;
    t.cell_begin = skip_rules(after, end);
    return t.cell_begin;
  }

  /// Read a table's token `i`, at `p`: a cell's or a row's end, or what is
  /// passed over whole. Gives where to read on.
  std::size_t table_token(TableCut& t, std::size_t i, std::size_t p, std::size_t end) const
  {
    const Node& tok = s.toks[i];
    if (is(tok, TokenKind::begin_group))
    {
      const auto g = group_at(s, p, end);
      return g ? g->end : tok.span.end;
    }
    if (is(tok, TokenKind::control_word))
    {
      const std::string_view name = s.word(i);
      if (name == "\\begin")
        if (const auto env = environment_at(i, end))
          return env->end;
      if (name == "\\tabularnewline")
        return close_row(t, tok.span.begin, tok.span.end, end);
    }
    else if (is(tok, TokenKind::control_symbol) && s.word(i) == "\\\\")
    {
      return close_row(t, tok.span.begin, tok.span.end, end);
    }
    else if (is(tok, TokenKind::text))
    {
      const std::size_t stop = std::min(tok.span.end, end);
      std::size_t q = p;
      while (q < stop && s.bytes[q] != '&')
        ++q;
      if (q < stop)
      {
        close_cell(t, q);
        t.cell_begin = skip_blank(q + 1, end);
        return q + 1;
      }
    }
    return tok.span.end;
  }

  /// The cells of a table whose body is [begin, end): cut at `&` and at
  /// `\\` (or `\tabularnewline`) outside braces and inner environments.
  [[nodiscard]] std::vector<std::vector<Cell>> cells(std::size_t begin, std::size_t end) const
  {
    TableCut t;
    t.cell_begin = skip_rules(begin, end);
    std::size_t p = t.cell_begin;
    while (p < end)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      p = table_token(t, i, p, end);
    }
    // A last row without `\\`, if anything is written in it.
    if (!t.row.empty() || trim_back(t.cell_begin, end) > t.cell_begin)
    {
      close_cell(t, end);
      t.rows.push_back(std::move(t.row));
    }
    return std::move(t.rows);
  }

  /// The environment begun at token `i`, if it is closed before `limit`.
  [[nodiscard]] std::optional<Env> environment_at(std::size_t i, std::size_t limit) const
  {
    const auto mark = env_mark(s.toks, i, s.bytes);
    if (!mark || !mark->begin)
      return std::nullopt;
    if (s.toks[mark->next - 1].span.end > limit)
      return std::nullopt;
    const auto close = match_end(s, *mark, limit);
    if (!close)
      return std::nullopt;
    Env env;
    env.begin = s.toks[i].span.begin;
    env.args_from = s.toks[mark->next - 1].span.end;
    env.body_end = s.toks[close->end_token].span.begin;
    env.end = s.toks[close->next - 1].span.end;
    env.name = mark->name_span;
    env.end_name = s.toks[close->next - 2].span;
    env.entry = is_verbatim_environment(mark->name) ? nullptr : environment_entry(mark->name, view.theorems);
    return env;
  }

  /// The blocks of a stretch, with the paragraph being collected.
  struct BlockRun
  {
    std::vector<Block> out{};
    // The paragraph being collected.
    std::size_t para_begin{npos};
    std::size_t para_end{0};
    // Set while the paragraph is exactly one overlay wrapper.
    std::optional<Overlay> sole_wrapper{};
    Span sole_content{};
    bool line_start{false};

    void extend(std::size_t b, std::size_t e)
    {
      if (para_begin == npos)
        para_begin = b;
      else
        sole_wrapper.reset();
      para_end = e;
      line_start = false;
    }

    void flush()
    {
      if (para_begin == npos)
        return;
      Block t;
      t.kind = BlockKind::text;
      t.span = {para_begin, para_end};
      t.content = t.span;
      if (sole_wrapper)
      {
        t.content = sole_content;
        t.overlay = std::move(*sole_wrapper);
      }
      out.push_back(std::move(t));
      para_begin = npos;
      sole_wrapper.reset();
    }

    void add(Block b)
    {
      flush();
      out.push_back(std::move(b));
      line_start = false;
    }

    /// Ordinary text [p, stop) of `bytes`: a blank line ends the
    /// paragraph. Gives `stop`.
    std::size_t text_run(std::string_view bytes, std::size_t p, std::size_t stop)
    {
      for (; p < stop; ++p)
      {
        const char c = bytes[p];
        if (c == '\n')
        {
          if (line_start)
            flush(); // a blank line ends the paragraph
          line_start = true;
        }
        else if (c != ' ' && c != '\t' && c != '\r')
        {
          extend(p, p + 1);
        }
      }
      return stop;
    }
  };

  /// A control symbol at token `i`, at `p`: `\[` begins display math
  /// through the next `\]`; anything else is part of the paragraph.
  std::size_t control_symbol(BlockRun& run, std::size_t i, std::size_t p, std::size_t stop, std::size_t end) const
  {
    const Node& tok = s.toks[i];
    if (s.word(i) == "\\[")
    {
      std::size_t k = i + 1;
      while (k < s.toks.size() && s.toks[k].span.begin < end &&
             !(is(s.toks[k], TokenKind::control_symbol) && s.word(k) == "\\]"))
        ++k;
      if (k < s.toks.size() && s.toks[k].span.begin < end)
      {
        Block m;
        m.kind = BlockKind::math;
        m.span = {tok.span.begin, s.toks[k].span.end};
        m.content = trim({tok.span.end, s.toks[k].span.begin}, s.bytes);
        run.add(std::move(m));
        return s.toks[k].span.end;
      }
    }
    run.extend(p, stop);
    return stop;
  }

  /// `\begin` at token `i`: an environment closed before `end`, or one
  /// opened but not closed here, whose rest is kept as it is. Nothing when
  /// it begins no environment.
  std::optional<std::size_t> begin_environment(BlockRun& run, std::size_t i, std::size_t end)
  {
    if (const auto env = environment_at(i, end))
    {
      run.add(environment(*env));
      return env->end;
    }
    if (!env_mark(s.toks, i, s.bytes))
      return std::nullopt;
    const Node& tok = s.toks[i];
    Block raw;
    raw.kind = BlockKind::raw;
    raw.span = {tok.span.begin, trim_back(tok.span.begin + 1, end)};
    raw.content = raw.span;
    run.add(std::move(raw));
    return end;
  }

  /// `\frametitle` or `\framesubtitle`: the first of each is the frame's.
  void frame_title(Role role, const Args& args, Span whole)
  {
    // Signatures: \frametitle<[{  and  \framesubtitle<{
    const std::optional<Span>& group = args.at[role == Role::frame_title ? 2 : 1];
    if (!group)
      return;
    if (role == Role::frame_title && !view.title)
    {
      view.title = inner(*group);
      view.title_source = whole;
      view.title_form = TitleForm::command;
    }
    if (role == Role::frame_subtitle && !view.subtitle)
    {
      view.subtitle = inner(*group);
      view.subtitle_source = whole;
      view.subtitle_form = TitleForm::command;
    }
  }

  /// A transition command, `name`, at `tok`: the first is the frame's.
  void transition(std::string_view name, const Node& tok, const Args& args, Span whole)
  {
    // \transduration<…>{seconds} is the effect's length, not an effect.
    if (name == "transduration")
    {
      if (const std::optional<Span>& seconds = args.at[1]; !view.duration && args.ok && seconds)
      {
        view.duration = inner(*seconds);
        view.duration_source = whole;
      }
    }
    else if (!view.transition)
    {
      view.transition = command_name(tok);
      view.transition_source = whole;
    }
  }

  /// A wrapper, `\only<…>{…}` and its kind, around blocks: one block inside
  /// takes the wrapper as its overlay; more are a group.
  Block wrapped_blocks(const Node& tok, Span whole, Span content, Overlay o)
  {
    std::vector<Block> children = blocks(content.begin, content.end);
    if (children.size() == 1 && !children[0].overlay.present())
    {
      Block only = std::move(children[0]);
      only.span = whole;
      only.overlay = std::move(o);
      return only;
    }
    Block g;
    g.kind = BlockKind::group;
    g.span = whole;
    g.content = trim(content, s.bytes);
    g.name = command_name(tok);
    g.overlay = std::move(o);
    g.children = std::move(children);
    return g;
  }

  /// A wrapper around blocks, or in a paragraph: the paragraph's overlay
  /// when it is all there is in it.
  void wrapper(BlockRun& run, const Node& tok, Span spec, Span group, Span whole)
  {
    const Span content = inner(group);
    Overlay o = overlay(OverlayForm::wrapper, spec, command_name(tok));
    o.group = group;
    if (block_level(content.begin, content.end))
    {
      run.add(wrapped_blocks(tok, whole, content, std::move(o)));
    }
    else if (run.para_begin == npos)
    {
      run.extend(whole.begin, whole.end);
      run.sole_wrapper = std::move(o);
      run.sole_content = trim(content, s.bytes);
    }
    else
    {
      run.extend(whole.begin, whole.end);
    }
  }

  /// `\onslide<…>` and its kind with no group after them: a marker block.
  [[nodiscard]] Block overlay_marker(const Node& tok, Span spec, Span whole) const
  {
    Block m;
    m.kind = BlockKind::pause;
    m.span = whole;
    m.content = inner(spec);
    m.name = command_name(tok);
    m.overlay = overlay(OverlayForm::on_command, spec, command_name(tok));
    return m;
  }

  /// A picture, `file` its file argument.
  [[nodiscard]] Block image(const Node& tok, const Args& args, Span file, Span whole) const
  {
    Block img;
    img.kind = BlockKind::image;
    img.span = whole;
    img.content = trim(inner(file), s.bytes);
    img.name = command_name(tok);
    if (const std::optional<Span>& options = args.at[1])
      img.options = inner(*options);
    if (const std::optional<Span>& spec = args.at[0])
      img.overlay = overlay(OverlayForm::on_command, *spec, command_name(tok));
    return img;
  }

  /// A command whose output is made for it, as `\tableofcontents`.
  [[nodiscard]] static Block generated(const Node& tok, const Args& args, Span whole)
  {
    Block g;
    g.kind = BlockKind::generated;
    g.span = whole;
    g.content = command_name(tok);
    g.name = command_name(tok);
    if (const std::optional<Span>& options = args.at[0])
      g.options = inner(*options);
    return g;
  }

  [[nodiscard]] Block pause(const Node& tok, Span whole) const
  {
    Block b;
    b.kind = BlockKind::pause;
    b.span = whole;
    b.content = command_name(tok);
    b.name = command_name(tok);
    b.overlay = recorded(OverlayForm::on_command, tok.span.begin);
    return b;
  }

  /// A control word at token `i`, at `p`, by its role in the catalog.
  /// Gives where to read on.
  std::size_t command(BlockRun& run, std::size_t i, std::size_t p, std::size_t stop, std::size_t end)
  {
    const Node& tok = s.toks[i];
    const std::string_view name = s.word(i).substr(1);
    const Entry* entry = find_command(name);
    const Role role = entry ? entry->role : Role::none;
    const Args args = entry ? arguments(s, tok.span.end, end, entry->signature) : Args{};
    const Span whole{tok.span.begin, entry ? args.end : tok.span.end};
    const std::optional<Span>& first = args.at[0];
    const std::optional<Span>& second = args.at[1];
    const std::optional<Span>& third = args.at[2];

    if ((role == Role::frame_title || role == Role::frame_subtitle) && args.ok)
    {
      run.flush();
      frame_title(role, args, whole);
    }
    else if (role == Role::note && args.ok && third)
    {
      run.flush();
      view.notes.push_back(inner(*third));
      view.note_sources.push_back(whole);
    }
    else if (role == Role::transition)
      transition(name, tok, args, whole);
    else if (role == Role::wrapper && args.ok && first && second)
      wrapper(run, tok, *first, *second, whole);
    else if (role == Role::overlay_marker && first)
    {
      // \onslide<…>{text}: the text follows as an ordinary group.
      if (group_at(s, args.end, end))
        run.extend(whole.begin, whole.end);
      else
        run.add(overlay_marker(tok, *first, whole));
    }
    else if (role == Role::image && args.ok && third)
      run.add(image(tok, args, *third, whole));
    else if (role == Role::generated)
      run.add(generated(tok, args, whole));
    else if (role == Role::pause)
      run.add(pause(tok, whole));
    else
    {
      // Inline styles, \alt, \temporal and anything the catalog does not
      // know belong to the paragraph; their arguments are ordinary groups.
      run.extend(p, stop);
      return stop;
    }
    return whole.end;
  }

  /// Read the token `i`, at `p`, into `run`. Gives where to read on.
  std::size_t block_token(BlockRun& run, std::size_t i, std::size_t p, std::size_t end)
  {
    const Node& tok = s.toks[i];
    const std::size_t stop = std::min(tok.span.end, end);
    if (is(tok, TokenKind::comment))
    {
      run.line_start = true;
      return stop;
    }
    if (is(tok, TokenKind::text))
      return run.text_run(s.bytes, p, stop);
    if (is(tok, TokenKind::begin_group))
    {
      const auto g = group_at(s, p, end);
      run.extend(p, g ? g->end : stop);
      return g ? g->end : stop;
    }
    if (is(tok, TokenKind::control_symbol))
      return control_symbol(run, i, p, stop, end);
    if (!is(tok, TokenKind::control_word))
    { // verbatim, a stray brace
      run.extend(p, stop);
      return stop;
    }
    if (s.word(i) == "\\begin")
      if (const auto next = begin_environment(run, i, end))
        return *next;
    return command(run, i, p, stop, end);
  }

  /// The blocks in [begin, end), in order.
  [[nodiscard]] std::vector<Block> blocks(std::size_t begin, std::size_t end)
  {
    BlockRun run;
    std::size_t p = begin;
    while (p < end)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      p = block_token(run, i, p, end);
    }
    run.flush();
    return std::move(run.out);
  }

  /// A wrapper, as `\only<…>{…}`, around a list item.
  struct ItemWrapper
  {
    Span spec;  // whole <…>
    Span group; // whole {…}
    Span command;
  };

  /// Where one list item starts.
  struct ItemStart
  {
    std::size_t begin{};      // the \item, or the wrapper around it
    std::size_t item_token{}; // index of the \item control word
    std::optional<ItemWrapper> wrapper;
  };

  /// If [b, e) is a wrapper's content holding exactly one \item with
  /// nothing but spacing commands before it, the index of that \item.
  [[nodiscard]] std::optional<std::size_t> sole_item(std::size_t b, std::size_t e) const
  {
    std::optional<std::size_t> found;
    std::size_t p = b;
    while (p < e)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      const std::size_t stop = std::min(tok.span.end, e);
      if (is(tok, TokenKind::begin_group))
      {
        const auto g = group_at(s, p, e);
        p = g ? g->end : stop;
        continue;
      }
      if (is(tok, TokenKind::text))
      {
        if (!found && !is_blank(s.bytes.substr(p, stop - p)))
          return std::nullopt;
      }
      else if (is(tok, TokenKind::control_word))
      {
        const std::string_view name = s.word(i).substr(1);
        if (name == "begin")
        {
          if (!found)
            return std::nullopt;
          if (const auto env = environment_at(i, e))
          {
            p = env->end;
            continue;
          }
        }
        else if (name == "item")
        {
          if (found)
            return std::nullopt;
          found = i;
        }
      }
      else if (is(tok, TokenKind::control_symbol) || is(tok, TokenKind::verbatim))
      {
        if (!found)
          return std::nullopt;
      }
      p = stop;
    }
    return found;
  }

  /// At control word `i`, before `e`, an `\item` or a wrapper around one
  /// starts an item, and an environment is passed over. Gives where to read
  /// on when that is past the token.
  std::optional<std::size_t> item_start(std::vector<ItemStart>& starts, std::size_t i, std::size_t e) const
  {
    const Node& tok = s.toks[i];
    const std::string_view name = s.word(i).substr(1);
    if (name == "begin")
    {
      if (const auto env = environment_at(i, e))
        return env->end;
      return std::nullopt;
    }
    if (name == "item")
    {
      ItemStart start;
      start.begin = tok.span.begin;
      start.item_token = i;
      starts.push_back(start);
      return std::nullopt;
    }
    const Entry* entry = find_command(name);
    if (!entry || entry->role != Role::wrapper)
      return std::nullopt;
    const Args args = arguments(s, tok.span.end, e, entry->signature);
    const std::optional<Span>& spec = args.at[0];
    const std::optional<Span>& group = args.at[1];
    if (!args.ok || !spec || !group)
      return std::nullopt;
    const Span content = inner(*group);
    if (const auto sole = sole_item(content.begin, content.end))
    {
      ItemStart start;
      start.begin = tok.span.begin;
      start.item_token = *sole;
      start.wrapper = ItemWrapper{.spec = *spec, .group = *group, .command = command_name(tok)};
      starts.push_back(start);
    }
    return args.end;
  }

  /// Where the items of a list whose body is [b, e) start.
  [[nodiscard]] std::vector<ItemStart> item_starts(std::size_t b, std::size_t e) const
  {
    std::vector<ItemStart> starts;
    std::size_t p = b;
    while (p < e)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      const std::size_t stop = std::min(tok.span.end, e);
      if (is(tok, TokenKind::begin_group))
      {
        const auto g = group_at(s, p, e);
        p = g ? g->end : stop;
        continue;
      }
      if (is(tok, TokenKind::control_word))
      {
        if (const auto next = item_start(starts, i, e))
        {
          p = *next;
          continue;
        }
      }
      p = stop;
    }
    return starts;
  }

  /// The item that starts at `start` and runs to `raw_end`, where the next
  /// one starts.
  [[nodiscard]] Block item(const ItemStart& start, std::size_t raw_end)
  {
    const Node& item_tok = s.toks[start.item_token];
    Block out;
    out.kind = BlockKind::item;
    out.name = command_name(item_tok);
    const std::optional<ItemWrapper>& around = start.wrapper;
    const std::size_t trimmed_end = trim_back(start.begin, raw_end);
    const std::size_t item_end = around ? std::max(trimmed_end, around->group.end) : trimmed_end;
    out.span = {start.begin, item_end};

    // The item's own text ends at the wrapper's closing brace, or where
    // the item ends.
    const std::size_t text_limit = around ? inner(around->group).end : item_end;
    const Args args = arguments(s, item_tok.span.end, text_limit, "<[");
    if (const std::optional<Span>& label = args.at[1])
      out.label = inner(*label);
    const std::size_t content_begin = skip_blank(args.end, text_limit);
    const std::size_t content_end = std::max(content_begin, trim_back(content_begin, text_limit));
    out.content = {content_begin, content_end};

    if (around)
    {
      out.overlay = overlay(OverlayForm::wrapper, around->spec, around->command);
      out.overlay.group = around->group;
    }
    else if (const std::optional<Span>& spec = args.at[0])
      out.overlay = overlay(OverlayForm::on_command, *spec, out.name);
    else
      out.overlay = recorded(OverlayForm::inherited, item_tok.span.begin);

    out.children = blocks(content_begin, content_end);
    if (around)
    {
      std::vector<Block> tail = blocks(around->group.end, item_end);
      std::ranges::move(tail, std::back_inserter(out.children));
    }
    return out;
  }

  /// The items of a list whose body is [b, e).
  [[nodiscard]] std::vector<Block> items(std::size_t b, std::size_t e)
  {
    const std::vector<ItemStart> starts = item_starts(b, e);
    std::vector<Block> out;
    for (std::size_t k = 0; k < starts.size(); ++k)
      out.push_back(item(starts[k], k + 1 < starts.size() ? starts[k + 1].begin : e));
    return out;
  }

  /// Where one column starts: a `column` environment, or `\column`.
  struct ColumnStart
  {
    std::size_t begin{};
    std::size_t token{};
    std::optional<Env> env;
  };

  /// Where the columns of a `columns` environment whose body is [b, e)
  /// start.
  [[nodiscard]] std::vector<ColumnStart> column_starts(std::size_t b, std::size_t e) const
  {
    std::vector<ColumnStart> starts;
    std::size_t p = b;
    while (p < e)
    {
      const std::size_t i = s.at(p);
      if (i >= s.toks.size())
        break;
      const Node& tok = s.toks[i];
      const std::size_t stop = std::min(tok.span.end, e);
      if (is(tok, TokenKind::begin_group))
      {
        const auto g = group_at(s, p, e);
        p = g ? g->end : stop;
        continue;
      }
      if (is(tok, TokenKind::control_word))
      {
        const std::string_view name = s.word(i).substr(1);
        if (name == "begin")
        {
          if (const auto env = environment_at(i, e))
          {
            if (env->entry && env->entry->role == Role::column)
              starts.push_back({env->begin, i, env});
            p = env->end;
            continue;
          }
        }
        else if (name == "column")
        {
          starts.push_back({tok.span.begin, i, std::nullopt});
        }
      }
      p = stop;
    }
    return starts;
  }

  /// A column begun by `\column{width}` at `start`, running to `raw_end`.
  [[nodiscard]] Block column(const ColumnStart& start, std::size_t raw_end)
  {
    const Node& tok = s.toks[start.token];
    const Args args = arguments(s, tok.span.end, raw_end, "[{");
    Block out;
    out.kind = BlockKind::column;
    out.name = command_name(tok);
    const std::size_t end = std::max(trim_back(start.begin, raw_end), args.end);
    out.span = {start.begin, end};
    if (const std::optional<Span>& options = args.at[0])
      out.options = inner(*options);
    if (const std::optional<Span>& label = args.at[1])
      out.label = inner(*label);
    out.content = trim({args.end, end}, s.bytes);
    out.children = blocks(args.end, end);
    return out;
  }

  /// The columns of a `columns` environment whose body is [b, e): either
  /// `column` environments or stretches begun by `\column{width}`.
  [[nodiscard]] std::vector<Block> columns(std::size_t b, std::size_t e)
  {
    const std::vector<ColumnStart> starts = column_starts(b, e);
    std::vector<Block> out;
    for (std::size_t k = 0; k < starts.size(); ++k)
    {
      const ColumnStart& start = starts[k];
      if (start.env)
        out.push_back(environment(*start.env));
      else
        out.push_back(column(start, k + 1 < starts.size() ? starts[k + 1].begin : e));
    }
    return out;
  }
};

/// A frame view's places lie in order inside the frame: edits insert
/// options, a title or blocks there.
void require_in_order(const FrameView& v)
{
  require(v.span.begin <= v.options_insert && v.options_insert <= v.body.begin && v.body.begin <= v.body.end &&
            v.body.end <= v.span.end,
          "a frame's options place, body and end lie in order inside it");
}

/// Whether the bracket `[…]` after a frame's overlay holds its default
/// overlay, `[<…>]`; if so, the view takes it.
bool frame_default_overlay(FrameView& out, Span bracket, std::string_view bytes)
{
  const Span in = trim(inner(bracket), bytes);
  const std::string_view written = text(in, bytes);
  if (written.size() < 2 || written.front() != '<' || written.back() != '>')
    return false;
  out.default_overlay = Span{in.begin + 1, in.end - 1};
  return true;
}

/// A frame view's options, the blocks of its body, and its slides when
/// they are known.
void frame_view_body(FrameView& out, const Scan& s)
{
  if (out.options_span)
    out.options = options_in(s, *out.options_span);
  require_in_order(out);
  const OverlayScan overlays = scan_overlays(s, out.body, out.theorems);
  Parser parser{s, overlays, out};
  out.blocks = parser.blocks(out.body.begin, out.body.end);
  const bool breaks =
    std::ranges::any_of(out.options, [&](const Option& o) { return text(o.key, s.bytes) == "allowframebreaks"; });
  if (overlays.known && !out.overlay && !out.default_overlay && !breaks)
    out.slides = overlays.slides;
}

/// \frame<overlay>[<default overlay>][options]{body}: the braces hold the
/// body, and a title can only be \frametitle in it.
void command_frame_view(FrameView& out, const Scan& s, const FrameCommand& f)
{
  out.command_form = true;
  out.options_insert = f.options_insert;
  if (f.overlay)
    out.overlay = inner(*f.overlay);
  if (f.first_bracket)
  {
    if (frame_default_overlay(out, *f.first_bracket, s.bytes))
    {
      out.options_insert = f.first_bracket->end;
      if (f.second_bracket)
        out.options_span = inner(*f.second_bracket);
    }
    else
    {
      out.options_span = inner(*f.first_bracket);
    }
  }
  out.body = inner(f.body);
  frame_view_body(out, s);
}

/// The `\end{frame}` token, when it is the last thing in the region.
std::optional<std::size_t> frame_end_token(const Scan& s)
{
  for (std::size_t k = s.toks.size(); k-- > 0;)
  {
    if (!is(s.toks[k], TokenKind::control_word))
      continue;
    const auto m = env_mark(s.toks, k, s.bytes);
    if (m && !m->begin && m->name == "frame" && m->next == s.toks.size())
      return k;
    return std::nullopt;
  }
  return std::nullopt;
}

/// \begin{frame}<overlay>[<default overlay>][options]{title}{subtitle},
/// its arguments from `p` and its `\end{frame}` at `body_end`.
void environment_frame_view(FrameView& out, const Scan& s, std::size_t p, std::size_t body_end)
{
  auto next = [&](auto reader) -> std::optional<Span> {
    const auto q = skip_space(s, p, body_end);
    if (!q)
      return std::nullopt;
    const std::optional<Span> found = reader(s, *q, body_end);
    if (found)
      p = found->end;
    return found;
  };
  out.options_insert = p;
  if (const auto spec = next(overlay_at))
  {
    out.overlay = inner(*spec);
    out.options_insert = p;
  }
  if (const auto first = next(bracket_at))
  {
    if (frame_default_overlay(out, *first, s.bytes))
    {
      out.options_insert = p;
      if (const auto second = next(bracket_at))
        out.options_span = inner(*second);
    }
    else
    {
      out.options_span = inner(*first);
    }
  }
  if (const auto title = next(group_at))
  {
    out.title = inner(*title);
    out.title_source = *title;
    out.title_form = TitleForm::argument;
    if (const auto subtitle = next(group_at))
    {
      out.subtitle = inner(*subtitle);
      out.subtitle_source = *subtitle;
      out.subtitle_form = TitleForm::argument;
    }
  }
  out.body = {p, body_end};
  frame_view_body(out, s);
}

} // namespace deck::beamer

export namespace deck::beamer
{

/// Whether a listing's options, such as escapeinside or commandchars, let
/// TeX into its code. What is drawn is then not what is written, so it is
/// edited as source.
[[nodiscard]] bool listing_lets_tex_in(std::string_view options)
{
  for (const std::string_view key :
       {"escapeinside", "escapechar", "escapebegin", "mathescape", "texcl", "texcomments", "commandchars"})
    if (options.contains(key))
      return true;
  return false;
}

/// The view of one `frame` region of a tree made by `read`. Views point
/// into `bytes` and are only good until the file is edited.
[[nodiscard]] FrameView view(const Node& frame, std::string_view bytes, std::span<const std::string> theorems = {})
{
  FrameView out;
  out.theorems.assign(theorems.begin(), theorems.end());
  out.span = frame.span;
  out.body = frame.span;
  out.options_insert = frame.span.begin;

  const Scan s{bytes, frame.children};
  if (const auto f = frame_command_at(s, frame.span.end); f && f->body.end == frame.span.end)
  {
    command_frame_view(out, s, *f);
    return out;
  }

  const auto open = env_mark(s.toks, 0, bytes);
  const std::optional<std::size_t> close = frame_end_token(s);
  if (!open || !open->begin || open->name != "frame" || !close || *close < open->next)
  {
    // Not the shape `read` promises; keep it whole.
    if (!frame.span.empty())
    {
      Block raw;
      raw.kind = BlockKind::raw;
      raw.span = frame.span;
      raw.content = frame.span;
      raw.name = {frame.span.begin, frame.span.begin};
      out.blocks.push_back(std::move(raw));
    }
    return out;
  }
  environment_frame_view(out, s, s.toks[open->next - 1].span.end, s.toks[*close].span.begin);
  return out;
}

/// A cataloged command found in a region, with its arguments.
struct Command
{
  const Entry* entry{nullptr};
  Span span; // the control word through its last argument
  Span name; // without the backslash
  bool star{false};
  /// One slot per argument of the entry's signature (the star excluded),
  /// each without its delimiters.
  std::array<std::optional<Span>, 6> args;
};

/// The cataloged commands written directly in a region, outside braces
/// and outside frames, in order. This is how the preamble's title data,
/// class and theme, and the sections between frames, are found.
[[nodiscard]] std::vector<Command> commands(const Node& region, std::string_view bytes)
{
  std::vector<Command> out;
  const Scan s{bytes, region.children};
  const std::size_t end = region.span.end;
  std::size_t p = region.span.begin;
  while (p < end)
  {
    const std::size_t i = s.at(p);
    if (i >= s.toks.size())
      break;
    const Node& tok = s.toks[i];
    if (is(tok, TokenKind::begin_group))
    {
      const auto g = group_at(s, p, end);
      p = g ? g->end : tok.span.end;
      continue;
    }
    if (is(tok, TokenKind::control_word))
    {
      const std::string_view name = s.word(i).substr(1);
      if (const Entry* entry = find_command(name))
      {
        const Args args = arguments(s, tok.span.end, end, entry->signature);
        if (args.ok)
        {
          Command c;
          c.entry = entry;
          c.span = {tok.span.begin, args.end};
          c.name = {tok.span.begin + 1, tok.span.end};
          c.star = args.star;
          for (std::size_t k = 0; k < Args::max; ++k)
            if (const std::optional<Span>& a = args.at[k])
              c.args[k] = inner(*a);
          out.push_back(c);
          p = args.end;
          continue;
        }
      }
    }
    p = tok.span.end;
  }
  return out;
}

} // namespace deck::beamer
