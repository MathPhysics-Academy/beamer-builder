// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// deck.beamer:format
//
// What the Format sidebar shows for a selection, and the edit each control
// makes. Every setting comes from a catalog entry; the window only draws what
// `settings` returns and sends back what changed.
//
// A setting is set or "not set"; not set is a state of its own, never the
// default written out. Setting and unsetting are each one edit, and
// unsetting removes exactly what setting added.
module;
// The labels are marked for translation with this, which lupdate finds;
// the window translates them where it shows them. The module takes no Qt.
#define QT_TRANSLATE_NOOP(context, text) text

export module deck.beamer:format;

import std;
import deck.core;
import :tokens;
import :syntax;
import :catalog;
import :views;
import :outline;
import :edits;
import :align;

export namespace deck::beamer
{

/// Which part of the selection a setting belongs to; the sidebar groups
/// them, most specific first.
enum class Target : std::uint8_t
{
  block,
  frame,
  deck
};

/// What a setting acts on: the selected block (if any), its frame (if any),
/// and the deck's root file, whose `\documentclass` holds the class options.
struct Selected
{
  std::string_view frame_bytes;
  const FrameView* frame{nullptr};
  const Block* block{nullptr};
  /// The blocks the selected block sits among: where a new overlay takes
  /// its style from.
  std::span<const Block> siblings;
  /// What holds the selected block; null at the top of its frame. An
  /// alignment environment there is the block's alignment.
  const Block* parent{nullptr};
  std::string_view root_bytes;
  const Node* root_tree{nullptr};
};

struct Setting
{
  const Entry* entry{nullptr};
  Target target{Target::frame};
  /// The option key, flag or other name this setting writes. Empty when the
  /// entry's names are alternatives, such as `t c b s`; `choices` holds them.
  std::string key;
  std::string label;
  Control control{Control::none};
  /// For a choice: what may be chosen.
  std::vector<std::string> choices;
  /// Whether the source has it at all.
  bool set{false};
  /// As read: a flag's value is empty; a choice's is the name chosen.
  std::string value;
  /// The key may be written alone, with no value (`shrink`, `fragile`).
  bool flag_ok{false};
  /// There is no "not set": an environment's name can only be changed.
  bool required{false};
  /// Shown but edited only in the source: a Show entry, or a value the app
  /// does not read, such as an overlay from the list's default.
  bool source_only{false};
};

} // namespace deck::beamer

namespace deck::beamer
{

namespace format_detail
{

/// The label of an entry that has one of its own, whatever its key.
[[nodiscard]] std::optional<std::string> entry_label(std::string_view id)
{
  if (id == "frame.title")
    return QT_TRANSLATE_NOOP("Format", "Title");
  if (id == "frame.subtitle")
    return QT_TRANSLATE_NOOP("Format", "Subtitle");
  if (id == "overlay.wrapper")
    return QT_TRANSLATE_NOOP("Format", "Appears on");
  if (id.ends_with(".align"))
    return QT_TRANSLATE_NOOP("Format", "Alignment");
  if (id.ends_with(".kind") || id.starts_with("math.display"))
    return QT_TRANSLATE_NOOP("Format", "Kind");
  if (id == "deck.aspectratio")
    return QT_TRANSLATE_NOOP("Format", "Aspect ratio");
  if (id == "deck.fontsize")
    return QT_TRANSLATE_NOOP("Format", "Font size");
  if (id == "deck.variant")
    return QT_TRANSLATE_NOOP("Format", "Variant");
  if (id == "frame.transition")
    return QT_TRANSLATE_NOOP("Format", "Transition");
  if (id == "frame.transition.duration")
    return QT_TRANSLATE_NOOP("Format", "Transition seconds");
  if (id == "frame.note")
    return QT_TRANSLATE_NOOP("Format", "Note");
  if (id == "deck.titlegraphic")
    return QT_TRANSLATE_NOOP("Format", "Title graphic");
  return std::nullopt;
}

/// A title datum's label: `\author`'s is "Author".
[[nodiscard]] std::string title_data_label(std::string_view key)
{
  // Written out, so each is marked; another key, capitalized.
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 7> title_words{{
    {"title", QT_TRANSLATE_NOOP("Format", "Title")},
    {"subtitle", QT_TRANSLATE_NOOP("Format", "Subtitle")},
    {"author", QT_TRANSLATE_NOOP("Format", "Author")},
    {"institute", QT_TRANSLATE_NOOP("Format", "Institute")},
    {"date", QT_TRANSLATE_NOOP("Format", "Date")},
    //: The PDF's subject field (its document properties), not a theme.
    {"subject", QT_TRANSLATE_NOOP("Format", "Subject")},
    {"keywords", QT_TRANSLATE_NOOP("Format", "Keywords")},
  }};
  for (const auto& [k, w] : title_words)
    if (k == key)
      return std::string{w};
  std::string word{key};
  word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
  return word;
}

/// An option's label: its key or flag in words, else the key as written.
[[nodiscard]] std::string option_label(std::string_view key)
{
  // Option keys and flags, in words; the key itself is the tooltip.
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 27> words{{
    //: A frame option: the frame drawn without the theme's headline,
    //: footline and sidebars.
    {"plain", QT_TRANSLATE_NOOP("Format", "Plain")},
    //: A frame option: less space between lines and paragraphs, to fit more.
    {"squeeze", QT_TRANSLATE_NOOP("Format", "Squeeze")},
    {"noframenumbering", QT_TRANSLATE_NOOP("Format", "No frame number")},
    //: A frame option needed for verbatim text and code listings; Beamer's
    //: name for it is "fragile".
    {"fragile", QT_TRANSLATE_NOOP("Format", "Fragile (verbatim)")},
    {"allowframebreaks", QT_TRANSLATE_NOOP("Format", "Break over slides")},
    {"allowdisplaybreaks", QT_TRANSLATE_NOOP("Format", "Break equations")},
    {"shrink", QT_TRANSLATE_NOOP("Format", "Shrink to fit")},
    {"label", QT_TRANSLATE_NOOP("Format", "Label")},
    {"environment", QT_TRANSLATE_NOOP("Format", "Environment")},
    //: A columns option: the columns together take the text's width only,
    //: not the slide's whole width.
    {"onlytextwidth", QT_TRANSLATE_NOOP("Format", "Only text width")},
    {"totalwidth", QT_TRANSLATE_NOOP("Format", "Total width")},
    {"width", QT_TRANSLATE_NOOP("Format", "Width")},
    {"height", QT_TRANSLATE_NOOP("Format", "Height")},
    {"scale", QT_TRANSLATE_NOOP("Format", "Scale")},
    {"keepaspectratio", QT_TRANSLATE_NOOP("Format", "Keep aspect ratio")},
    {"angle", QT_TRANSLATE_NOOP("Format", "Angle")},
    //: A code listing's option: the programming language it is colored as.
    {"language", QT_TRANSLATE_NOOP("Format", "Language")},
    {"numbers", QT_TRANSLATE_NOOP("Format", "Line numbers")},
    {"draft", QT_TRANSLATE_NOOP("Format", "Draft")},
    {"ignorenonframetext", QT_TRANSLATE_NOOP("Format", "Ignore text outside frames")},
    {"compress", QT_TRANSLATE_NOOP("Format", "Compact navigation")},
    {"envcountsect", QT_TRANSLATE_NOOP("Format", "Number theorems by section")},
    {"notheorems", QT_TRANSLATE_NOOP("Format", "No theorem environments")},
    {"noamsthm", QT_TRANSLATE_NOOP("Format", "Without amsthm")},
    {"noamssymb", QT_TRANSLATE_NOOP("Format", "Without amssymb")},
    {"leqno", QT_TRANSLATE_NOOP("Format", "Equation numbers on the left")},
    {"fleqn", QT_TRANSLATE_NOOP("Format", "Equations flush left")},
  }};
  for (const auto& [k, w] : words)
    if (k == key)
      return std::string{w};
  return std::string{key};
}

/// The label of entry `e`'s setting for `key`.
[[nodiscard]] std::string label_for(const Entry& e, std::string_view key)
{
  const std::string_view id = e.id;
  if (auto label = entry_label(id))
    return std::move(*label);
  if (id.starts_with("deck.") && !key.empty() && e.role == Role::title_data)
    return title_data_label(key);
  return option_label(key);
}

/// A value without the one pair of braces `braced` may have added.
[[nodiscard]] std::string unbraced(std::string_view v)
{
  if (v.size() >= 2 && v.front() == '{' && v.back() == '}')
    v = v.substr(1, v.size() - 2);
  return std::string{v};
}

/// The settings one option list gives: every catalog entry hosted there.
void option_settings(std::vector<Setting>& out, Target target, std::string_view host, Shape shape,
                     std::string_view bytes, const std::optional<OptionList>& list)
{
  std::vector<Option> options;
  if (list && list->inner)
    options = options_of(bytes, *list->inner);
  auto find = [&](std::string_view key) { return find_option_named(bytes, options, key); };
  for (const Entry& e : catalog())
  {
    if (e.shape != shape || e.host != host)
      continue;
    const std::vector<std::string_view> names = names_of(e);
    auto base = [&](std::string_view key) {
      Setting s;
      s.entry = &e;
      s.target = target;
      s.key = std::string{key};
      s.label = label_for(e, key);
      s.control = e.control;
      s.source_only = e.level == Level::show || !list;
      return s;
    };
    if (names.size() > 1 && e.control == Control::choice)
    {
      // Alternatives: one of the names is written.
      Setting s = base({});
      for (const std::string_view n : names)
        s.choices.emplace_back(n);
      for (const std::string_view n : names)
        if (find(n) != nullptr)
        {
          s.set = true;
          s.value = std::string{n};
        }
      out.push_back(std::move(s));
      continue;
    }
    for (const std::string_view key : names)
    {
      // One setting per name: several independent flags (`leqno fleqn`),
      // or one key with a value.
      Setting s = base(key);
      if (e.control == Control::choice)
        for (const auto v : std::views::split(e.values, ' '))
          s.choices.emplace_back(v.begin(), v.end());
      // A frame option may be written alone (`shrink`, `fragile`); an
      // image's size may not.
      s.flag_ok = host == "frame" && e.control != Control::text;
      if (const Option* o = find(key))
      {
        s.set = true;
        s.value = o->value ? unbraced(text(*o->value, bytes)) : std::string{};
      }
      out.push_back(std::move(s));
    }
  }
}

/// The block's alignment, for a block that can be aligned or has one.
void align_setting(std::vector<Setting>& out, const Selected& at)
{
  const Block& b = *at.block;
  const Alignment a = alignment_of(at.frame_bytes, b, at.parent);
  if (a.wrapper == nullptr && !can_align(b))
    return;
  Setting s;
  s.entry = find_environment("center");
  s.target = Target::block;
  s.label = label_for(*s.entry, {});
  s.control = Control::choice;
  for (const std::string_view n : names_of(*s.entry))
    s.choices.emplace_back(n);
  s.set = a.wrapper != nullptr;
  if (s.set)
    s.value = std::string{text(a.wrapper->name, at.frame_bytes)};
  out.push_back(std::move(s));
}

/// The block's settings.
void block_settings(std::vector<Setting>& out, const Selected& at)
{
  const Block& b = *at.block;
  const std::string_view bytes = at.frame_bytes;
  // An environment with alternative spellings: its name. An alignment's
  // is its Alignment, below.
  if (!b.end_name.empty())
    if (const Entry* e = find_environment(text(b.name, bytes));
        e != nullptr && names_of(*e).size() > 1 && e->level == Level::edit && e->id != "block.align")
    {
      Setting s;
      s.entry = e;
      s.target = Target::block;
      s.label = label_for(*e, {});
      s.control = Control::choice;
      for (const std::string_view n : names_of(*e))
        s.choices.emplace_back(n);
      s.set = true;
      s.value = std::string{text(b.name, bytes)};
      s.required = true;
      out.push_back(std::move(s));
    }
  // The slides it appears on.
  if (b.kind != BlockKind::pause && b.kind != BlockKind::raw && b.kind != BlockKind::listing)
  {
    Setting s;
    s.entry = find_command("uncover");
    s.target = Target::block;
    s.label = label_for(*s.entry, {});
    s.control = Control::slides;
    const OverlayForm form = b.overlay.form;
    s.set = form == OverlayForm::on_command || form == OverlayForm::on_environment || form == OverlayForm::wrapper;
    if (s.set)
      s.value = std::string{text(b.overlay.spec, bytes)};
    else if (form == OverlayForm::inherited && b.overlay.evaluated)
      s.value = describe(b.overlay.ranges); // its slides, worked out
    // From the list's default: changed on the list, or in the source.
    s.source_only = form == OverlayForm::inherited;
    out.push_back(std::move(s));
  }
  align_setting(out, at);
  if (b.kind == BlockKind::image)
    option_settings(out, Target::block, "includegraphics", Shape::option_key, bytes, block_options(bytes, b));
  if (b.kind == BlockKind::columns)
    option_settings(out, Target::block, "columns", Shape::option_key, bytes, block_options(bytes, b));
  if (b.kind == BlockKind::listing && text(b.name, bytes) == "lstlisting")
    option_settings(out, Target::block, "lstlisting", Shape::option_key, bytes, block_options(bytes, b));
}

/// The frame's settings.
void frame_settings(std::vector<Setting>& out, const Selected& at)
{
  const FrameView& f = *at.frame;
  const std::string_view bytes = at.frame_bytes;
  auto command_setting = [&](std::string_view command, std::string key, Control control,
                             const std::optional<Span>& value) {
    Setting s;
    s.entry = find_command(command);
    s.target = Target::frame;
    s.key = std::move(key);
    s.label = label_for(*s.entry, s.key);
    s.control = control;
    s.set = value.has_value();
    if (value)
      s.value = std::string{text(*value, bytes)};
    return s;
  };
  out.push_back(command_setting("frametitle", "frametitle", Control::text, f.title));
  out.push_back(command_setting("framesubtitle", "framesubtitle", Control::text, f.subtitle));
  option_settings(out, Target::frame, "frame", Shape::option_key, bytes, frame_options(f));

  Setting transition = command_setting("transfade", "transition", Control::choice, f.transition);
  for (const std::string_view n : names_of(*transition.entry))
    transition.choices.emplace_back(n);
  out.push_back(std::move(transition));
  out.push_back(command_setting("transduration", "transduration", Control::number, f.duration));
  Setting note =
    command_setting("note", "note", Control::text, f.notes.empty() ? std::nullopt : std::optional<Span>{f.notes[0]});
  note.source_only = f.notes.size() > 1;
  out.push_back(std::move(note));
}

/// The deck's settings: title data, then the class options.
void deck_settings(std::vector<Setting>& out, const Selected& at)
{
  const std::vector<TitleDatum> data = title_data(at.root_bytes, *at.root_tree);
  for (const Entry& e : catalog())
  {
    if (e.role != Role::title_data)
      continue;
    Setting s;
    s.entry = &e;
    s.target = Target::deck;
    s.key = std::string{e.names};
    s.label = label_for(e, s.key);
    s.control = Control::text;
    if (const auto it = std::ranges::find(data, e.names, &TitleDatum::command); it != data.end())
    {
      s.set = true;
      s.value = std::string{text(it->value, at.root_bytes)};
    }
    out.push_back(std::move(s));
  }
  option_settings(out, Target::deck, "documentclass", Shape::class_option, at.root_bytes,
                  class_options(at.root_bytes, *at.root_tree));
}

/// The edit for a setting that has an edit of its own; nothing for one
/// written in an option list.
[[nodiscard]] std::optional<EditResult> own_change(const Selected& at, const Setting& s,
                                                   std::optional<std::string_view> value)
{
  const std::string_view id = s.entry->id;
  if (s.target == Target::block)
  {
    if (at.block == nullptr || at.frame == nullptr)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no block selected"));
    const std::string_view bytes = at.frame_bytes;
    // `change` has turned away a required setting left unset.
    if (s.required && value)
      return rename_environment(bytes, *at.frame, *at.block, *value);
    if (id == "overlay.wrapper")
      return set_overlay(bytes, *at.frame, *at.block, value, sibling_style(bytes, at.siblings));
    if (id == "block.align")
      return set_alignment(bytes, *at.frame, *at.block, at.parent, value);
  }
  if (s.target == Target::frame && (id == "frame.title" || id == "frame.subtitle"))
  {
    if (at.frame == nullptr)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no frame selected"));
    if (value && value->empty())
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "an empty title: leave it unset instead"));
    return set_title(at.frame_bytes, *at.frame, id == "frame.title" ? TitlePart::title : TitlePart::subtitle, value);
  }
  if (s.target == Target::frame &&
      (id == "frame.transition" || id == "frame.transition.duration" || id == "frame.note"))
  {
    if (at.frame == nullptr)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no frame selected"));
    if (id == "frame.transition")
      return set_transition(at.frame_bytes, *at.frame, value);
    if (id == "frame.note")
      return set_note(at.frame_bytes, *at.frame, value);
    return set_transition_duration(at.frame_bytes, *at.frame, value);
  }
  if (s.target == Target::deck && s.entry->role == Role::title_data)
  {
    if (at.root_tree == nullptr)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no deck"));
    if (value && value->empty())
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "empty: leave it unset instead"));
    return set_title_data(at.root_bytes, *at.root_tree, s.key, value);
  }
  return std::nullopt;
}

/// The option list a setting is written in, and the bytes it is read from.
struct OptionPlace
{
  std::string_view bytes;
  std::optional<OptionList> list;
};

/// The frame's options, the block's, or \documentclass's, as `s.target`
/// says; the list is empty where there is none.
[[nodiscard]] std::expected<OptionPlace, std::string> option_place(const Selected& at, const Setting& s)
{
  OptionPlace out;
  switch (s.target)
  {
    case Target::block:
      out.bytes = at.frame_bytes;
      out.list = block_options(out.bytes, *at.block);
      break;
    case Target::frame:
      if (at.frame == nullptr)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no frame selected"));
      out.bytes = at.frame_bytes;
      out.list = frame_options(*at.frame);
      break;
    case Target::deck:
      if (at.root_tree == nullptr)
        return std::unexpected(QT_TRANSLATE_NOOP("Messages", "no deck"));
      out.bytes = at.root_bytes;
      out.list = class_options(out.bytes, *at.root_tree);
      break;
  }
  return out;
}

/// The edit to an option list that gives `s` the value `value`, or
/// removes it (`nullopt`).
[[nodiscard]] EditResult option_change(std::string_view bytes, const OptionList& list, const Setting& s,
                                       std::optional<std::string_view> value)
{
  if (s.key.empty())
  {
    // Alternatives: replace whichever is written, or remove it.
    std::vector<std::string_view> names;
    for (const std::string& c : s.choices)
      names.push_back(c);
    if (value)
      return set_choice_option(bytes, list, names, *value);
    return unset_option(bytes, list, s.value);
  }
  if (!value)
    return unset_option(bytes, list, s.key);
  if (s.control == Control::toggle || (value->empty() && s.flag_ok))
    return set_option(bytes, list, s.key, std::nullopt);
  if (value->empty())
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` needs a value"), s.key));
  if (!s.choices.empty() && !std::ranges::contains(s.choices, *value))
    return std::unexpected(std::format(QT_TRANSLATE_NOOP("Messages", "`{}` is not one of the choices"), *value));
  return set_option(bytes, list, s.key, *value);
}

} // namespace format_detail

export {

  /// Every setting the catalog has for the selection: the block's, then the
  /// frame's, then the deck's.
  [[nodiscard]] std::vector<Setting> settings(const Selected& at)
  {
    using namespace format_detail;
    std::vector<Setting> out;

    if (at.block != nullptr && at.frame != nullptr)
      block_settings(out, at);
    if (at.frame != nullptr)
      frame_settings(out, at);
    if (at.root_tree != nullptr)
      deck_settings(out, at);
    return out;
  }

  /// The edit that gives `s` the value `value`, or unsets it with `nullopt`;
  /// a flag's value is empty. The splices are in the frame's file for a
  /// block or frame, and in the root file for the deck.
  [[nodiscard]] EditResult change(const Selected& at, const Setting& s, std::optional<std::string_view> value)
  {
    using namespace format_detail;
    if (s.source_only)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this is edited in the source"));
    if (!value && s.required)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "this cannot be left unset"));
    if (auto own = own_change(at, s, value))
      return std::move(*own);
    // An option list: the frame's, the block's, or \documentclass's.
    const auto place = option_place(at, s);
    if (!place)
      return std::unexpected(place.error());
    if (!place->list)
      return std::unexpected(QT_TRANSLATE_NOOP("Messages", "there is no option list to write it in"));
    return option_change(place->bytes, *place->list, s, value);
  }

} // export

} // namespace deck::beamer
