// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The find bar, a part of the source pane. Find searches the frame shown,
// its file or, with Whole Deck, every file of the deck; Replace works one
// match at a time or on all at once.
//
// Include after window-qt.hpp, `import std;` and our modules: this header
// includes nothing (see window-kit.hpp).
#pragma once

namespace deck::app
{

class WindowCore;
class SourcePane;

class FindBar
{
  // Shares the window's translation context.
  Q_DECLARE_TR_FUNCTIONS(Window)

public:
  /// Makes the bar, hidden, in `pane`'s `source_box` above the source.
  FindBar(WindowCore& core, SourcePane& pane, QWidget* source_box);
  FindBar(const FindBar&) = delete;
  FindBar& operator=(const FindBar&) = delete;

  [[nodiscard]] QWidget* bar() const;
  /// Edit ▸ Find…, with the Replace row when `replace` is true.
  void open(bool replace);
  /// Find Next or Previous; opens the bar when there is nothing to look for.
  void again(bool forward);
  /// The pane's edit was read back, so a waiting Replace All goes on.
  void pane_read_back();
  /// The pane's edit was refused, so a waiting Replace All stops.
  void pane_refused();

private:
  void close();
  /// Goes to the next or previous match. The search runs through the pane,
  /// the rest of its file and, with Whole Deck, the other files in the order
  /// TeX reads them, wrapping round. False when there is no match.
  bool step(bool forward);
  void build_find_row(QVBoxLayout* find_rows);
  void build_replace_row(QVBoxLayout* find_rows);
  // The parts of step().
  bool not_found();
  bool round_in_pane(bool forward, const QString& needle, QTextDocument::FindFlags flags);
  [[nodiscard]] std::pair<std::size_t, std::size_t> search_bounds(const std::filesystem::path& file, std::size_t size,
                                                                  bool pane_is_file) const;
  [[nodiscard]] std::optional<std::pair<std::filesystem::path, Span>>
  next_match(const std::vector<std::filesystem::path>& files, const std::filesystem::path& file, std::size_t after,
             std::size_t before, bool forward, const QString& needle, Qt::CaseSensitivity cs) const;
  void show_found(const std::filesystem::path& found_file, Span found);
  void replace_one();
  void replace_all();
  /// Replace All as one edit across the deck's files `source`, or in the
  /// pane alone. `file` is a copy because showing the whole file reloads
  /// the pane.
  void replace_through_deck(session::Session& session, const session::Source& source, const QString& needle);
  void replace_in_pane(const QString& needle, std::filesystem::path file);
  void update_count();
  /// The files Find searches from `here`: only `here` for This File or a
  /// file outside the deck, else every deck file in order from `here`.
  [[nodiscard]] std::vector<std::filesystem::path> find_files(const std::filesystem::path& here) const;

  WindowCore& core_;
  SourcePane& pane_;
  QWidget* find_bar{nullptr};
  QLineEdit* find_field{nullptr};
  QWidget* replace_row{nullptr};
  QLineEdit* replace_field{nullptr};
  QLabel* find_count{nullptr};
  QCheckBox* find_case{nullptr};
  /// Whole Deck (0) or This File (1).
  QComboBox* find_scope{nullptr};
  /// The last place Find found by reading the files (not the pane), so
  /// that going back from a frame's head does not find it again.
  std::optional<std::pair<std::filesystem::path, Span>> find_last;
  /// Replace All through the deck, waiting for the pane's typing to be read
  /// back first.
  bool replace_all_waiting{false};
};

} // namespace deck::app
