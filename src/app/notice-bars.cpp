// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The notice bars under the source. See notice-bars.hpp.
#include "window.hpp"

#include "window-qt.hpp"

import std;
import deck.core;
import deck.beamer;
import deck.engine;
import deck.compile;
import deck.pdf;
import deck.session;

#include "notice-bars.hpp"
#include "tex-jobs.hpp"
#include "window-core.hpp"
#include "window-kit.hpp"

namespace deck::app
{

using namespace kit;
namespace fs = std::filesystem;

NoticeBars::NoticeBars(WindowCore& core, QWidget* source_box) : core_{core}, source_box_{source_box} {}

QWidget* NoticeBars::make_rescued_bar()
{
  const BarParts made = notice_bar(source_box_, "rescuedBar", "rescuedLabel");
  rescued_bar_ = made.bar;
  rescued_label_ = made.label;
  auto* restore_button = new QPushButton{tr("Restore"), rescued_bar_};
  restore_button->setObjectName("rescuedRestore");
  //: Edits rescued after the app stopped unexpectedly: throw them away.
  auto* drop_button = new QPushButton{tr("Discard"), rescued_bar_};
  drop_button->setObjectName("rescuedDiscard");
  made.row->addWidget(restore_button);
  made.row->addWidget(drop_button);
  rescued_bar_->hide();
  auto answer_rescued = [this](bool keep) {
    const auto& snap = core_.snapshot();
    session::Session* session = core_.deck_session();
    if (session != nullptr && snap && !snap->rescued.empty())
      session->restore(snap->rescued.front(), keep);
  };
  QObject::connect(restore_button, &QPushButton::clicked, restore_button, [answer_rescued] { answer_rescued(true); });
  QObject::connect(drop_button, &QPushButton::clicked, drop_button, [answer_rescued] { answer_rescued(false); });
  return rescued_bar_;
}

QWidget* NoticeBars::make_package_bar()
{
  const BarParts made = notice_bar(source_box_, "packageBar", "packageLabel");
  package_bar_ = made.bar;
  package_label_ = made.label;
  package_button_ = new QPushButton{tr("Install It"), package_bar_};
  package_button_->setObjectName("installPackage");
  made.row->addWidget(package_button_);
  package_bar_->hide();
  QObject::connect(package_button_, &QPushButton::clicked, package_button_, [this] { start_package_install(); });
  return package_bar_;
}

QWidget* NoticeBars::make_engine_bar()
{
  const BarParts made = notice_bar(source_box_, "engineBar", "engineLabel");
  engine_bar_ = made.bar;
  engine_label_ = made.label;
  engine_button_ = new QPushButton{tr("Keep This"), engine_bar_};
  engine_button_->setObjectName("keepEngine");
  engine_button_->setToolTip(tr("Add a % !TEX program line to the top of the deck, so it is built "
                                "this way everywhere"));
  made.row->addWidget(engine_button_);
  // Or only out of the way, the deck left as it is.
  auto* engine_dismiss = new QPushButton{tr("Dismiss"), engine_bar_};
  engine_dismiss->setObjectName("dismissEngine");
  engine_dismiss->setToolTip(tr("Hide this for this deck; nothing in the deck changes"));
  made.row->addWidget(engine_dismiss);
  QObject::connect(engine_dismiss, &QPushButton::clicked, engine_dismiss, [this] {
    if (const auto& snap = core_.snapshot(); snap && snap->source)
      engine_dismissed_ = snap->source->deck.root;
    engine_bar_->hide();
  });
  engine_bar_->hide();
  QObject::connect(engine_button_, &QPushButton::clicked, engine_button_, [this] { keep_engine(); });
  return engine_bar_;
}

QWidget* NoticeBars::make_fonts_bar()
{
  const BarParts made = notice_bar(source_box_, "fontsBar", "fontsLabel");
  fonts_bar_ = made.bar;
  fonts_label_ = made.label;
  for (std::size_t k = 0; k < fonts_buttons_.size(); ++k)
  {
    fonts_buttons_[k] = new QPushButton{fonts_bar_};
    fonts_buttons_[k]->setObjectName(QString{"fontsFix%1"}.arg(k + 1));
    made.row->addWidget(fonts_buttons_[k]);
    QObject::connect(fonts_buttons_[k], &QPushButton::clicked, fonts_buttons_[k], [this, k] {
      if (fonts_actions_[k])
      {
        // A copy: what it does may change the bar's.
        const std::function<void()> act = fonts_actions_[k];
        act();
        return;
      }
      if (!fonts_fixes_[k])
        return;
      core_.edit_root(fonts_fixes_[k]);
      fonts_bar_->hide();
    });
  }
  fonts_bar_->hide();
  return fonts_bar_;
}

QWidget* NoticeBars::make_programs_bar()
{
  const BarParts made = notice_bar(source_box_, "programsBar", "programsLabel");
  programs_bar_ = made.bar;
  programs_label_ = made.label;
  programs_safe_button_ = new QPushButton{tr("Allow Safe List"), programs_bar_};
  programs_safe_button_->setObjectName("allowSafeList");
  programs_safe_button_->setToolTip(tr("Let this deck run the programs on TeX's own list "
                                       "(kpsewhich, repstopdf, makeindex…)"));
  programs_any_button_ = new QPushButton{tr("Allow Any Program…"), programs_bar_};
  programs_any_button_->setObjectName("allowAnyProgram");
  made.row->addWidget(programs_safe_button_);
  made.row->addWidget(programs_any_button_);
  programs_bar_->hide();
  QObject::connect(programs_safe_button_, &QPushButton::clicked, programs_safe_button_,
                   [this] { allow_programs(engine::Programs::safe_list); });
  QObject::connect(programs_any_button_, &QPushButton::clicked, programs_any_button_,
                   [this] { allow_programs(engine::Programs::any); });
  return programs_bar_;
}

void NoticeBars::add_programs_menu(QMenu* file)
{
  programs_menu_ = file->addMenu(tr("Programs This Deck May Run"));
  programs_menu_->setObjectName("programsMenu");
  auto* programs_group = new QActionGroup{programs_menu_};
  //: File ▸ Programs This Deck May Run: no programs at all.
  const QString no_programs = tr("None");
  for (const auto& [p, text, name] :
       {std::tuple{engine::Programs::none, no_programs, "programsNone"},
        std::tuple{engine::Programs::safe_list, tr("TeX's Safe List"), "programsSafeList"},
        std::tuple{engine::Programs::any, tr("Any Program…"), "programsAny"}})
  {
    QAction* a = programs_menu_->addAction(text);
    a->setObjectName(name);
    a->setCheckable(true);
    a->setData(static_cast<int>(p));
    programs_group->addAction(a);
    QObject::connect(a, &QAction::triggered, a, [this, p] {
      update_programs_menu(); // checked again only once it is so
      if (p != open_deck_programs())
        allow_programs(p);
    });
  }
  QObject::connect(programs_menu_, &QMenu::aboutToShow, programs_menu_, [this] { update_programs_menu(); });
  update_programs_menu();
}

void NoticeBars::update()
{
  update_rescued_bar();
  update_package_bar();
  update_engine_bar();
  update_fonts_bar();
  update_programs_bar();
  update_programs_menu();
}

void NoticeBars::tint(const QColor& attention, const QColor& offer)
{
  for (QWidget* bar : {programs_bar_, fonts_bar_})
    if (bar != nullptr)
      tint_bar(bar, attention);
  for (QWidget* bar : {package_bar_, engine_bar_})
    if (bar != nullptr)
      tint_bar(bar, offer);
}

void NoticeBars::undismiss_engine() { engine_dismissed_.clear(); }

void NoticeBars::start_package_install()
{
  if (core_.tex_jobs().busy() || (package_file_.empty() && !package_uplatex_ && !package_cyrillic_))
    return;
  package_button_->setEnabled(false);
  const bool uplatex = package_uplatex_;
  const bool cyrillic = package_cyrillic_;
  const engine::TexOwner owner = package_theirs_ ? engine::TexOwner::user : engine::TexOwner::app;
  package_label_->setText(uplatex    ? tr("Installing upLaTeX and its Japanese fonts…")
                          : cyrillic ? tr("Installing the Cyrillic fonts…")
                                     : tr("Installing the package that holds %1…").arg(qstr(package_file_)));
  const fs::path bin = package_bin_;
  const std::string file = uplatex ? "uplatex" : cyrillic ? "cyrillic" : package_file_;
  // Several packages as one: their names, and what the status bar calls them.
  const std::vector<std::string> several = uplatex    ? engine::uplatex_packages()
                                           : cyrillic ? engine::cyrillic_packages()
                                                      : std::vector<std::string>{};
  const QString called = uplatex ? QString{"upLaTeX"} : tr("the Cyrillic fonts");
  core_.tex_jobs().install_packages(bin, file, several, called, owner);
}

void NoticeBars::package_installed(const TexJobResult& result)
{
  package_button_->setEnabled(true);
  if (!result.error.isEmpty())
  {
    package_label_->setText(result.error);
    return;
  }
  package_bar_->hide();
  package_file_.clear();
  package_uplatex_ = false;
  package_cyrillic_ = false;
  core_.say(tr("Installed %1; building again.").arg(result.value), 6000);
  if (session::Session* session = core_.deck_session())
    session->reload();
}

void NoticeBars::update_rescued_bar()
{
  const auto& snap = core_.snapshot();
  if (!snap || snap->rescued.empty())
  {
    rescued_bar_->hide();
    return;
  }
  const fs::path& file = snap->rescued.front();
  rescued_label_->setText(tr("Beamer Builder stopped unexpectedly, and your unsaved edits to %1 were "
                             "kept. Restore them, as unsaved edits you can undo?")
                            .arg(from_path(file.filename())));
  rescued_bar_->show();
}

bool NoticeBars::offers_packages(const fs::path& bin) const
{
  if (bin.empty())
    return false;
  if (!core_.tex_jobs().root().empty() && engine::installed_by_us(bin, core_.tex_jobs().root()))
    return true;
  // Tests give their own installer, and their own TeX to go with it.
  return !core_.window_options().install_package && engine::takes_packages(bin);
}

void NoticeBars::update_package_bar()
{
  if (core_.tex_jobs().busy())
    return;
  // The build failed on a file its TeX lacks. The TeX this app installed, or
  // the user's own TeX Live, changes only when the user clicks.
  std::optional<std::string> file;
  bool cyrillic = false;
  fs::path bin;
  look_for_missing_file(file, cyrillic, bin);
  package_cyrillic_ = cyrillic;
  // Or the deck is Japanese and needs upLaTeX, which that TeX lacks, or
  // lacks the fonts its PDF writer needs. Engine and fonts come as one offer.
  package_uplatex_ = false;
  if (!file && !cyrillic && core_.snapshot())
    look_for_uplatex(bin);
  if (!file && !package_uplatex_ && !package_cyrillic_)
  {
    package_bar_->hide();
    package_file_.clear();
    return;
  }
  package_file_ = file.value_or("");
  package_bin_ = bin;
  package_theirs_ = core_.tex_jobs().root().empty() || !engine::installed_by_us(bin, core_.tex_jobs().root());
  say_package_offer();
  package_bar_->show();
}

void NoticeBars::look_for_missing_file(std::optional<std::string>& file, bool& cyrillic, fs::path& bin) const
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->latest || !snap->latest->truth || snap->latest->succeeded())
    return;
  const compile::Built& b = *snap->latest->truth;
  for (const beamer::Report& r : b.reports)
  {
    file = engine::missing_file(r.message.text);
    if (file)
      break;
  }
  // Or on a font that comes with TeX Live, asked for by its file's name.
  if (!file)
    if (const auto font = beamer::font_not_found(b.run.log))
      file = beamer::tex_live_font_file(*font);
  bin = b.program.parent_path();
  if (file && !offers_packages(bin))
    file.reset();
  // Or on a Cyrillic font's metrics, which Metafont makes from packages
  // that TeX lacks: offered as one, and not again once they are there.
  if (!file && std::ranges::any_of(b.reports,
                                   [](const beamer::Report& r) { return engine::lacks_cyrillic_font(r.message.text); }))
    cyrillic = offers_packages(bin) && !engine::has_packages(bin, engine::cyrillic_packages());
}

void NoticeBars::look_for_uplatex(fs::path& bin)
{
  const auto& snap = core_.snapshot();
  if (snap->latest && snap->latest->truth && compile::lacks_japanese_fonts(*snap->latest->truth))
  {
    bin = snap->latest->truth->program.parent_path();
    package_uplatex_ = offers_packages(bin);
  }
  else if (!snap->latest && snap->error == "uplatex not found")
  {
    // Into the TeX this app installed, if there is one; else the one
    // the other engines are found in.
    for (const std::string& folder : core_.current_settings().tools.tex_folders)
      if (!core_.tex_jobs().root().empty() && engine::installed_by_us(folder, core_.tex_jobs().root()))
      {
        bin = folder;
        package_uplatex_ = true;
        break;
      }
    if (!package_uplatex_)
      if (const auto other = engine::find_program("pdflatex", core_.session_options().compile.tools))
      {
        bin = other->program.parent_path();
        package_uplatex_ = offers_packages(bin);
      }
  }
}

void NoticeBars::say_package_offer()
{
  // The user's own TeX is named by its folder: it is theirs that changes.
  const QString theirs = home_shortened(from_path(package_bin_));
  if (package_uplatex_)
    package_label_->setText(
      package_theirs_ ? tr("This deck is built with upLaTeX, the Japanese engine, and your TeX in %1 lacks it or its "
                           "Japanese fonts. Install them into that TeX (about 85 MB)?")
                          .arg(theirs)
                      : tr("This deck is built with upLaTeX, the Japanese engine, which the TeX this app "
                           "installed does not have. Install it and its Japanese fonts (about 85 MB)?"));
  else if (package_cyrillic_)
    package_label_->setText(
      package_theirs_ ? tr("The deck's Cyrillic text needs fonts that your TeX in %1 does not have. Install them "
                           "into that TeX (about 70 MB)?")
                          .arg(theirs)
                      : tr("The deck's Cyrillic text needs fonts that the TeX this app installed does not have. "
                           "Install them (about 70 MB)?"));
  else
    package_label_->setText(package_theirs_ ? tr("The deck needs %1, which your TeX in %2 does not have. "
                                                 "Install the package that holds it into that TeX?")
                                                .arg(qstr(package_file_), theirs)
                                            : tr("The deck needs %1, which the TeX this app installed does not "
                                                 "have. Install the package that holds it?")
                                                .arg(qstr(package_file_)));
}

namespace
{

QString engine_name(const std::string& program)
{
  if (program == "xelatex")
    return "XeLaTeX";
  if (program == "lualatex")
    return "LuaLaTeX";
  if (program == "pdflatex")
    return "pdfLaTeX";
  if (program == "uplatex")
    return "upLaTeX";
  return qstr(program);
}

} // namespace

void NoticeBars::update_engine_bar()
{
  const auto& snap = core_.snapshot();
  const compile::Built* b = snap && snap->latest && snap->latest->truth ? &*snap->latest->truth : nullptr;
  if (b == nullptr || b->engine.from != compile::EngineFrom::packages || !snap->source ||
      snap->source->revision <= engine_kept_through_ || snap->source->deck.root == engine_dismissed_)
  {
    engine_bar_->hide();
    return;
  }
  // The deck names its engine now, though the build on screen still guessed;
  // without this the bar comes back between Keep and the next build.
  if (const auto root = snap->source->deck.files.find(snap->source->deck.root);
      root != snap->source->deck.files.end() && beamer::program_comment(root->second.bytes))
  {
    engine_bar_->hide();
    return;
  }
  // The guess is the engine the settings name anyway: nothing to choose.
  if (b->engine.name == core_.current_settings().compile.engine)
  {
    engine_bar_->hide();
    return;
  }
  engine_label_->setText(tr("This deck doesn't name a TeX engine, so %1 was chosen: %2.")
                           .arg(engine_name(b->engine.name), library_message(b->engine.because)));
  if (b->engine.name == "uplatex")
    engine_label_->setText(engine_label_->text() + ' ' + tr("upLaTeX is supported in part, for now: an experiment."));
  engine_button_->setText(tr("Always Use %1").arg(engine_name(b->engine.name)));
  engine_bar_->setProperty("engine", qstr(b->engine.name));
  engine_bar_->show();
}

void NoticeBars::keep_engine()
{
  session::Session* session = core_.deck_session();
  const auto& snap = core_.snapshot();
  if (session == nullptr || !snap || !snap->source)
    return;
  const QString name = engine_bar_->property("engine").toString();
  if (name.isEmpty())
    return;
  const fs::path& root = snap->source->deck.root;
  deck::Change change{{root, {Splice{{0, 0}, "% !TEX program = " + name.toStdString() + "\n"}}}};
  session->edit(snap->source->revision, std::move(change));
  engine_kept_through_ = snap->source->revision;
  engine_bar_->hide();
  core_.say(tr("The deck now says to build with %1.").arg(engine_name(name.toStdString())), 5000);
}

/// What the fonts bar says, and its buttons' words and tips.
struct NoticeBars::FontsOffer
{
  QString said;
  std::array<QString, 4> labels;
  std::array<QString, 4> tips;
};

namespace
{

/// A font this computer has for a writing system, for XeLaTeX. The fontspec
/// `Script` is set only where letters are shaped, as in Indic and Thai.
struct ScriptFont
{
  QString family;
  QString option;
  QString name;
};

/// A writing system Qt knows, its fontspec Script, and the families that
/// have it in order of preference: macOS's, Noto's, then Windows'.
struct KnownScript
{
  QChar::Script script;
  QFontDatabase::WritingSystem system;
  const char* option;
  std::initializer_list<const char*> families;
};

const std::array<KnownScript, 19>& known_scripts()
{
  static const std::array<KnownScript, 19> known{{
    {QChar::Script_Greek, QFontDatabase::Greek, "", {"Helvetica", "Noto Sans", "Arial"}},
    {QChar::Script_Armenian, QFontDatabase::Armenian, "", {"Mshtakan", "Noto Sans Armenian", "Sylfaen"}},
    {QChar::Script_Georgian, QFontDatabase::Georgian, "", {"Helvetica", "Noto Sans Georgian", "Sylfaen"}},
    {QChar::Script_Devanagari,
     QFontDatabase::Devanagari,
     "Devanagari",
     {"Kohinoor Devanagari", "Noto Sans Devanagari", "Nirmala UI"}},
    {QChar::Script_Bengali, QFontDatabase::Bengali, "Bengali", {"Kohinoor Bangla", "Noto Sans Bengali", "Nirmala UI"}},
    {QChar::Script_Gurmukhi, QFontDatabase::Gurmukhi, "Gurmukhi", {"Gurmukhi MN", "Noto Sans Gurmukhi", "Nirmala UI"}},
    {QChar::Script_Gujarati,
     QFontDatabase::Gujarati,
     "Gujarati",
     {"Kohinoor Gujarati", "Noto Sans Gujarati", "Nirmala UI"}},
    {QChar::Script_Oriya, QFontDatabase::Oriya, "Oriya", {"Oriya Sangam MN", "Noto Sans Oriya", "Nirmala UI"}},
    {QChar::Script_Tamil, QFontDatabase::Tamil, "Tamil", {"Tamil Sangam MN", "Noto Sans Tamil", "Nirmala UI"}},
    {QChar::Script_Telugu, QFontDatabase::Telugu, "Telugu", {"Kohinoor Telugu", "Noto Sans Telugu", "Nirmala UI"}},
    {QChar::Script_Kannada,
     QFontDatabase::Kannada,
     "Kannada",
     {"Kannada Sangam MN", "Noto Sans Kannada", "Nirmala UI"}},
    {QChar::Script_Malayalam,
     QFontDatabase::Malayalam,
     "Malayalam",
     {"Malayalam Sangam MN", "Noto Sans Malayalam", "Nirmala UI"}},
    {QChar::Script_Sinhala,
     QFontDatabase::Sinhala,
     "Sinhala",
     {"Sinhala Sangam MN", "Noto Sans Sinhala", "Nirmala UI"}},
    {QChar::Script_Thai, QFontDatabase::Thai, "Thai", {"Thonburi", "Noto Sans Thai", "Tahoma"}},
    {QChar::Script_Lao, QFontDatabase::Lao, "Lao", {"Lao Sangam MN", "Noto Sans Lao", "Leelawadee UI"}},
    {QChar::Script_Tibetan, QFontDatabase::Tibetan, "Tibetan", {"Kailasa", "Noto Serif Tibetan", "Microsoft Himalaya"}},
    {QChar::Script_Myanmar,
     QFontDatabase::Myanmar,
     "Myanmar",
     {"Myanmar Sangam MN", "Noto Sans Myanmar", "Myanmar Text"}},
    {QChar::Script_Khmer, QFontDatabase::Khmer, "Khmer", {"Khmer Sangam MN", "Noto Sans Khmer", "Leelawadee UI"}},
    {QChar::Script_Hangul, QFontDatabase::Korean, "", {"Apple SD Gothic Neo", "Noto Sans CJK KR", "Malgun Gothic"}},
  }};
  return known;
}

/// A font for the writing system of `c`, by that order of preference; none
/// when the computer has none or Qt does not know the system.
std::optional<ScriptFont> font_for(char32_t c)
{
  const auto& known = known_scripts();
  const QChar::Script script = QChar::script(static_cast<char32_t>(c));
  const auto it = std::ranges::find(known, script, &KnownScript::script);
  if (it == known.end())
    return std::nullopt;
  const QStringList installed = QFontDatabase::families(it->system);
  QString family;
  for (const char* name : it->families)
    if (installed.contains(QString::fromUtf8(name)))
    {
      family = QString::fromUtf8(name);
      break;
    }
  if (family.isEmpty())
    for (const QString& f : installed)
      if (!f.startsWith('.'))
      {
        family = f;
        break;
      }
  if (family.isEmpty())
    return std::nullopt;
  // Qt adds " [foundry]" to a family several foundries make; TeX takes the bare name.
  if (const qsizetype foundry = family.lastIndexOf(" ["); foundry > 0 && family.endsWith(']'))
    family.truncate(foundry);
  return ScriptFont{family, QString::fromUtf8(it->option), QFontDatabase::writingSystemName(it->system)};
}

/// The splices of several edits of one file, in order, as one edit.
beamer::EditResult joined(std::initializer_list<beamer::EditResult> parts)
{
  std::vector<deck::Splice> out;
  for (const beamer::EditResult& p : parts)
  {
    if (!p)
      return p;
    out.insert(out.end(), p->begin(), p->end());
  }
  std::ranges::sort(out, {}, [](const deck::Splice& s) { return s.range.begin; });
  return out;
}

/// XeLaTeX, with the deck's text in `family` and its fontspec Script if any.
session::RootEdit system_font(std::string family, std::string option)
{
  return [family = std::move(family), option = std::move(option)](std::string_view b2, const Node& t) {
    const std::string with = option.empty() ? std::string{} : std::format("[Script={}]", option);
    std::vector<std::string> lines;
    if (!beamer::loads_package(b2, t, "fontspec"))
      lines.emplace_back("\\usepackage{fontspec}");
    lines.push_back(std::format("\\setmainfont{{{}}}{}", family, with));
    lines.push_back(std::format("\\setsansfont{{{}}}{}", family, with));
    return joined({beamer::set_program_line(b2, "xelatex"), beamer::add_preamble_lines(b2, t, lines)});
  };
}

} // namespace

void NoticeBars::update_fonts_bar()
{
  const auto& snap = core_.snapshot();
  fonts_fixes_ = {};
  fonts_actions_ = {};
  FontsOffer offer;
  if (fonts_downloading_)
  {
    fonts_bar_->hide();
    return;
  }
  forget_stale_not_downloaded();
  if (offer_awaited_fonts(offer))
  {
    show_fonts_offer(offer);
    return;
  }
  const compile::Built* b = snap && snap->source && snap->latest && !snap->latest->succeeded() && snap->latest->truth
                              ? &*snap->latest->truth
                              : nullptr;
  if (b == nullptr)
  {
    fonts_bar_->hide();
    return;
  }
  const auto root = snap->source->deck.files.find(snap->source->deck.root);
  if (root == snap->source->deck.files.end())
  {
    fonts_bar_->hide();
    return;
  }
  const std::string& bytes = root->second.bytes;
  const Node tree = beamer::read(bytes);
  if (const auto c = beamer::unset_character(b->run.log))
    offer_unset_character(offer, *c, bytes, tree);
  else
    offer_missing_font(offer, *b, bytes, tree);
  if (offer.said.isEmpty())
  {
    fonts_bar_->hide();
    return;
  }
  show_fonts_offer(offer);
}

bool NoticeBars::offer_awaited_fonts(FontsOffer& offer)
{
  const auto& snap = core_.snapshot();
  if (!fonts_not_downloaded_.isEmpty())
  {
    const QString list = QLocale{}.createSeparatedList(fonts_not_downloaded_);
    offer.said = fonts_not_downloaded_why_.isEmpty()
                   ? tr("macOS didn't download %1, which this deck uses.").arg(list)
                   //: %1 is a list of fonts, %2 why macOS failed, in its own words.
                   : tr("macOS didn't download %1, which this deck uses: %2").arg(list, fonts_not_downloaded_why_);
    offer_download(offer, fonts_not_downloaded_, tr("Try Again"),
                   tr("Asks macOS to download them again, then builds the deck again"));
    offer_build_without(offer);
    return true;
  }
  // The build waits on fonts macOS can download but has not. Offer to
  // download them first, or to build without them, macOS then offering each.
  if (snap && snap->state == session::State::waiting && !snap->fonts_held.empty())
  {
    QStringList held;
    for (const std::string& f : snap->fonts_held)
      held << qstr(f);
    //: %1 is a list of fonts.
    offer.said = tr("This deck uses %1, which macOS can download but hasn't yet. It builds once they're here.")
                   .arg(QLocale{}.createSeparatedList(held));
    offer_download(offer, held, tr("Download"), tr("Asks macOS to download them, then builds the deck"));
    offer_build_without(offer);
    return true;
  }
  return false;
}

void NoticeBars::show_fonts_offer(const FontsOffer& offer)
{
  fonts_label_->setText(offer.said);
  for (std::size_t k = 0; k < fonts_buttons_.size(); ++k)
  {
    fonts_buttons_[k]->setText(offer.labels[k]);
    fonts_buttons_[k]->setToolTip(offer.tips[k]);
    fonts_buttons_[k]->setVisible(static_cast<bool>(fonts_fixes_[k]) || static_cast<bool>(fonts_actions_[k]));
  }
  fonts_bar_->show();
}

void NoticeBars::forget_stale_not_downloaded()
{
  // Failed downloads stay on the bar while the latest build stops on one of
  // them; a build that ends otherwise lacked none of them.
  const auto& snap = core_.snapshot();
  std::error_code same_ec;
  if (!fonts_not_downloaded_.isEmpty() && snap && snap->source && snap->latest &&
      fs::equivalent(snap->source->deck.root, fonts_root_, same_ec))
  {
    const std::optional<std::string> stopped_on = !snap->latest->succeeded() && snap->latest->truth
                                                    ? beamer::font_not_found(snap->latest->truth->run.log)
                                                    : std::nullopt;
    if (!stopped_on || !fonts_not_downloaded_.contains(qstr(*stopped_on)))
      fonts_not_downloaded_.clear();
  }
}

void NoticeBars::offer_download(FontsOffer& offer, const QStringList& names, const QString& button, const QString& tip)
{
  // Ask macOS again, or open Font Book, which downloads them too. For ctex,
  // TeX Live's own Chinese fonts need no download.
  const auto& snap = core_.snapshot();
  offer.labels[0] = button;
  offer.tips[0] = tip;
  std::vector<std::string> wanted;
  for (const QString& n : names)
    wanted.push_back(n.toStdString());
  fonts_actions_[0] = [this, wanted] {
    download_fonts(wanted, [this] {
      if (session::Session* session = core_.deck_session(); session != nullptr && fonts_not_downloaded_.isEmpty())
        session->reload();
    });
  };
#if defined(__APPLE__)
  offer.labels[1] = tr("Open Font Book");
  offer.tips[1] = tr("Font Book downloads a font too: find it there and click Download");
  fonts_actions_[1] = [] { QDesktopServices::openUrl(QUrl::fromLocalFile("/System/Applications/Font Book.app")); };
#endif
  if (!snap || !snap->source)
    return;
  const auto r = snap->source->deck.files.find(snap->source->deck.root);
  if (r == snap->source->deck.files.end())
    return;
  if (!beamer::loads_package(r->second.bytes, beamer::read(r->second.bytes), "ctex"))
    return;
  offer_fandol(offer, 2);
}

void NoticeBars::offer_fandol(FontsOffer& offer, std::size_t k)
{
  offer.labels[k] = tr("Use TeX Live's Chinese Fonts");
  offer.tips[k] = tr("Gives ctex the option fontset=fandol: the Fandol fonts, which come with TeX Live and work "
                     "with every engine");
  fonts_fixes_[k] = [](std::string_view b2, const Node& t) {
    return beamer::pass_package_options(b2, t, "ctex", "fontset=fandol");
  };
}

void NoticeBars::offer_build_without(FontsOffer& offer)
{
  // Building without the fonts leaves macOS to offer each as TeX asks.
  const auto& snap = core_.snapshot();
  if (!snap || snap->state != session::State::waiting || snap->fonts_held.empty())
    return;
  offer.labels[3] = tr("Build Without Them");
  offer.tips[3] = tr("Builds now: macOS offers each font in turn as TeX asks for it, and the build waits on each");
  fonts_actions_[3] = [this, fonts = snap->fonts_held] {
    if (session::Session* session = core_.deck_session())
      session->build_without(fonts);
  };
}

void NoticeBars::offer_unset_character(FontsOffer& offer, char32_t c, const std::string& bytes, const Node& tree)
{
  const auto& snap = core_.snapshot();
  const QString shown = QString::fromUcs4(&c, 1);
  // A kanji is in the same block as Chinese characters: kana anywhere in
  // the deck make it Japanese.
  beamer::Script script = beamer::script_of(c);
  if (script == beamer::Script::han &&
      std::ranges::any_of(snap->source->deck.files, [](const auto& f) { return beamer::has_kana(f.second.bytes); }))
    script = beamer::Script::kana;
  switch (script)
  {
    case beamer::Script::cyrillic:
      offer.said = tr("This deck has Cyrillic letters (%1) that pdfLaTeX can't set with its usual fonts.").arg(shown);
      offer.labels[0] = tr("Add Cyrillic Fonts");
      offer.tips[0] = tr("Adds \\usepackage[T2A]{fontenc} to the preamble, TeX's encoding for Cyrillic");
      fonts_fixes_[0] = [](std::string_view b2, const Node& t) { return beamer::add_font_encoding(b2, t, "T2A"); };
      break;
    case beamer::Script::vietnamese:
      offer.said = tr("This deck has Vietnamese letters (%1) that pdfLaTeX can't set with its usual fonts.").arg(shown);
      offer.labels[0] = tr("Add Vietnamese Fonts");
      offer.tips[0] = tr("Adds \\usepackage[T5]{fontenc} to the preamble, TeX's encoding for Vietnamese");
      fonts_fixes_[0] = [](std::string_view b2, const Node& t) { return beamer::add_font_encoding(b2, t, "T5"); };
      break;
    case beamer::Script::han:
      offer_chinese(offer, shown);
      break;
    case beamer::Script::kana:
      offer_japanese(offer, shown);
      break;
    case beamer::Script::hangul:
      offer_korean(offer, c, shown, bytes, tree);
      break;
    case beamer::Script::right_to_left:
      offer.said = tr("This deck has text written right to left (%1), which pdfLaTeX can't set. It needs XeLaTeX "
                      "with polyglossia or bidi, which set its direction; the app can't set that up yet.")
                     .arg(shown);
      break;
    case beamer::Script::other:
      offer_other_script(offer, c, shown);
      break;
  }
}

void NoticeBars::offer_chinese(FontsOffer& offer, const QString& shown)
{
  offer.said = tr("This deck has Chinese characters (%1), which pdfLaTeX can't set.").arg(shown);
  offer.labels[0] = tr("Build with XeLaTeX and ctex");
  offer.tips[0] = tr("Names XeLaTeX in a % !TEX program line and loads ctex, which sets Chinese with fonts "
                     "this computer has");
  fonts_fixes_[0] = [](std::string_view b2, const Node& t) {
    if (beamer::loads_package(b2, t, "ctex"))
      return beamer::set_program_line(b2, "xelatex");
    const std::array<std::string, 1> ctex{"\\usepackage{ctex}"};
    return joined({beamer::set_program_line(b2, "xelatex"), beamer::add_preamble_lines(b2, t, ctex)});
  };
}

void NoticeBars::offer_japanese(FontsOffer& offer, const QString& shown)
{
  offer.said = tr("This deck has Japanese text (%1), which pdfLaTeX can't set.").arg(shown);
  offer.labels[0] = tr("Build with LuaLaTeX and LuaTeX-ja");
  offer.tips[0] = tr("Names LuaLaTeX in a % !TEX program line and loads luatexja, which sets Japanese with the "
                     "fonts that come with TeX Live");
  fonts_fixes_[0] = [](std::string_view b2, const Node& t) {
    if (beamer::loads_package(b2, t, "luatexja"))
      return beamer::set_program_line(b2, "lualatex");
    const std::array<std::string, 1> ja{"\\usepackage{luatexja}"};
    return joined({beamer::set_program_line(b2, "lualatex"), beamer::add_preamble_lines(b2, t, ja)});
  };
}

void NoticeBars::offer_korean(FontsOffer& offer, char32_t c, const QString& shown, const std::string& bytes,
                              const Node& tree)
{
  offer.said = tr("This deck has Korean text (%1), which pdfLaTeX can't set with its usual fonts.").arg(shown);
  // ko.TeX keeps pdfLaTeX, with TeX Live's Korean fonts.
  if (!beamer::loads_package(bytes, tree, "kotex"))
  {
    offer.labels[0] = tr("Add ko.TeX");
    offer.tips[0] = tr("Adds \\usepackage{kotex} to the preamble, which sets Korean with the fonts that come "
                       "with TeX Live");
    fonts_fixes_[0] = [](std::string_view b2, const Node& t) {
      const std::array<std::string, 1> ko{"\\usepackage{kotex}"};
      return beamer::add_preamble_lines(b2, t, ko);
    };
  }
  // Or, as for any other script, a font this computer has.
  if (const auto font = font_for(c))
  {
    const std::size_t k = fonts_fixes_[0] ? 1 : 0;
    offer.labels[k] = tr("Build with XeLaTeX and %1").arg(font->family);
    offer.tips[k] = tr("Names XeLaTeX in a % !TEX program line and sets the deck's text in %1, a font this "
                       "computer has with %2 in it; its other text is set in it too")
                      .arg(font->family, font->name);
    fonts_fixes_[k] = system_font(font->family.toStdString(), font->option.toStdString());
  }
}

void NoticeBars::offer_other_script(FontsOffer& offer, char32_t c, const QString& shown)
{
  if (const auto font = font_for(c))
  {
    //: %1 is a writing system's name (Devanagari, Thai), %2 a few of its characters.
    offer.said = tr("This deck has %1 text (%2), which pdfLaTeX can't set.").arg(font->name, shown);
    offer.labels[0] = tr("Build with XeLaTeX and %1").arg(font->family);
    offer.tips[0] = tr("Names XeLaTeX in a % !TEX program line and sets the deck's text in %1, a font this "
                       "computer has with %2 in it; its other text is set in it too")
                      .arg(font->family, font->name);
    fonts_fixes_[0] = system_font(font->family.toStdString(), font->option.toStdString());
  }
  else
  {
    offer.said =
      tr("This deck has a character (%1, U+%2) that pdfLaTeX can't set. Text in its writing system "
         "needs XeLaTeX or LuaLaTeX, with a font that has it.")
        .arg(shown, QString::number(static_cast<std::uint32_t>(c), 16).toUpper().rightJustified(4, QChar{'0'}));
  }
}

void NoticeBars::offer_missing_font(FontsOffer& offer, const compile::Built& b, const std::string& bytes,
                                    const Node& tree)
{
  const auto font = beamer::font_not_found(b.run.log);
  if (font && core_.window_options().font_downloadable(*font))
  {
    offer.said = tr("This deck uses the font %1, which macOS can download but hasn't yet.").arg(qstr(*font));
    offer_download(offer, {qstr(*font)},
                   //: %1 is a font's name.
                   tr("Download %1").arg(qstr(*font)), tr("Asks macOS to download it, then builds the deck again"));
    return;
  }
  if (font && on_windows && beamer::ctex_windows_font(*font) && b.run.log.contains("ctex") &&
      !bytes.contains("fontset=fandol") && !bytes.contains(*font))
  {
    // ctex's own Windows font set (the deck names no font itself), on a
    // Windows without all of its fonts.
    offer.said = tr("ctex looks for Windows's Chinese fonts, and this computer lacks one of them (%1). Windows has "
                    "them as an optional feature, Chinese (Simplified) Supplemental Fonts.")
                   .arg(qstr(*font));
    offer_fandol(offer, 0);
  }
  else if (font && b.engine.name == "lualatex" && beamer::loads_package(bytes, tree, "ctex"))
  {
    offer.said =
      tr("ctex looks for the Mac's Chinese fonts (%1), which LuaLaTeX can't find on this Mac.").arg(qstr(*font));
    offer_fandol(offer, 0);
    offer.labels[1] = tr("Build with XeLaTeX");
    offer.tips[1] = tr("Names XeLaTeX in a % !TEX program line: it finds the Mac's own fonts");
    fonts_fixes_[1] = [](std::string_view b2, const Node&) { return beamer::set_program_line(b2, "xelatex"); };
  }
}

engine::Programs NoticeBars::open_deck_programs() const
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return engine::Programs::none;
  return engine::programs_for(core_.current_settings().programs, snap->source->deck.root);
}

void NoticeBars::update_programs_bar()
{
  const auto& snap = core_.snapshot();
  const compile::Built* b = snap && snap->latest && snap->latest->truth ? &*snap->latest->truth : nullptr;
  const engine::Programs level = open_deck_programs();
  // Shown when a program was refused at this level or a package asks. With
  // any program allowed there is nothing more to allow.
  const bool wanted =
    b != nullptr && snap->source && level != engine::Programs::any &&
    (b->log.asks_for_programs || (level == engine::Programs::none ? !b->log.refused.empty() : b->log.refused_off_list));
  if (!wanted)
  {
    programs_bar_->hide();
    return;
  }
  // The program by name, not its whole command line.
  QString what;
  const int more = b->log.refused.empty() ? 0 : static_cast<int>(b->log.refused.size()) - 1;
  if (!b->log.refused.empty())
  {
    const std::string& command = b->log.refused.front();
    what = qstr(command.substr(0, command.find(' ')));
  }
  QString text;
  if (level == engine::Programs::safe_list)
    text = what.isEmpty() ? tr("A package in this deck needs more programs than TeX's safe list.")
           : more == 0
             ? tr("This deck tried to run %1, which is not on TeX's safe list.").arg(what)
             : tr("This deck tried to run %1 and %n more, which are not on TeX's safe list.", nullptr, more).arg(what);
  else
    text = what.isEmpty() ? tr("A package in this deck needs to run programs, which decks may not "
                               "unless you allow it.")
           : more == 0    ? tr("This deck tried to run %1. Decks run no programs unless you allow it.").arg(what)
                          : tr("This deck tried to run %1 and %n more. Decks run no programs unless you "
                               "allow it.",
                               nullptr, more)
                              .arg(what);
  programs_label_->setText(text);
  programs_safe_button_->setVisible(level == engine::Programs::none);
  programs_bar_->show();
}

void NoticeBars::update_programs_menu()
{
  const auto& snap = core_.snapshot();
  const bool open = snap && snap->source;
  const engine::Programs level = open_deck_programs();
  for (const auto those = programs_menu_->actions(); QAction* a : those)
  {
    a->setEnabled(open);
    a->setChecked(open && a->data().toInt() == static_cast<int>(level));
  }
}

void NoticeBars::allow_programs(engine::Programs p)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  if (p != engine::Programs::any)
  {
    set_programs(p);
    return;
  }
  auto* box = new QMessageBox{&core_.window()};
  box->setObjectName("allowAnyQuestion");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setIcon(QMessageBox::Warning);
  box->setWindowTitle(tr("Allow Any Program"));
  box->setText(tr("Let %1 run any program?").arg(from_path(snap->source->deck.root.filename())));
  box->setInformativeText(tr("Its TeX will be able to run any command as you, with your files and the "
                             "network: do this only for a deck you trust. Every other deck still runs "
                             "none. You can take it back in File ▸ Programs This Deck May Run."));
  QPushButton* yes = box->addButton(tr("Allow Any Program"), QMessageBox::AcceptRole);
  yes->setObjectName("allowAnyYes");
  QPushButton* no = box->addButton(tr("Cancel"), QMessageBox::RejectRole);
  no->setObjectName("allowAnyNo");
  box->setDefaultButton(no);
  // The deck asked about, even if another is open by the time of the click.
  const fs::path root = snap->source->deck.root;
  QObject::connect(box, &QMessageBox::buttonClicked, box, [this, yes, root](QAbstractButton* clicked) {
    const auto& now = core_.snapshot();
    if (clicked != yes || !now || !now->source || now->source->deck.root != root)
      return;
    set_programs(engine::Programs::any);
  });
  box->open();
}

void NoticeBars::set_programs(engine::Programs p)
{
  const auto& snap = core_.snapshot();
  if (!snap || !snap->source)
    return;
  core_.apply_settings(engine::with_programs(core_.current_settings(), snap->source->deck.root, p));
  programs_bar_->hide();
  update_programs_menu();
  constexpr std::array said{QT_TRANSLATE_NOOP("Window", "This deck may now run no programs."),
                            QT_TRANSLATE_NOOP("Window", "This deck may now run the programs on TeX's safe list."),
                            QT_TRANSLATE_NOOP("Window", "This deck may now run any program.")};
  core_.say(tr(said[static_cast<std::size_t>(p)]), 5000);
}

void NoticeBars::fonts_of(const fs::path& root, std::uint64_t round)
{
  fonts_not_downloaded_.clear();
  fonts_root_ = root;
  open_round_ = round;
}

void NoticeBars::download_fonts(std::vector<std::string> names, std::function<void()> then)
{
  core_.say(tr("Downloading fonts…"), 0);
  // Said for the deck open now; another opened meanwhile has its own.
  const std::uint64_t round = open_round_;
  fonts_not_downloaded_.clear();
  fonts_downloading_ = true;
  update_fonts_bar();
  const QPointer<Window> window{&core_.window()};
  auto on_main = [window](std::function<void()> f) {
    QMetaObject::invokeMethod(
      qApp,
      [window, f = std::move(f)] {
        if (window)
          f();
      },
      Qt::QueuedConnection);
  };
  core_.window_options().download_fonts(
    names,
    [this, on_main](double part) {
      on_main([this, part] { core_.say(tr("Downloading fonts… %1%").arg(static_cast<int>(part * 100)), 0); });
    },
    [this, on_main, names, round, then = std::move(then)](std::string failed) mutable {
      on_main([this, names = std::move(names), round, failed = std::move(failed), then = std::move(then)] {
        fonts_downloading_ = false;
        // macOS can say it is done without the face asked for, so each is
        // looked for again.
        QStringList still;
        for (const std::string& n : names)
          if (core_.window_options().font_downloadable(n))
            still << qstr(n);
        if (still.isEmpty())
        {
          core_.say(tr("Fonts downloaded."), 4000);
        }
        else
        {
          core_.say(failed.empty() ? tr("macOS didn't download %1.").arg(still.join(", "))
                                   : tr("The fonts were not downloaded: %1").arg(qstr(failed)),
                    8000);
          if (round == open_round_)
          {
            fonts_not_downloaded_ = still;
            fonts_not_downloaded_why_ = qstr(failed);
          }
        }
        then();
        update_fonts_bar();
      });
    });
}

} // namespace deck::app
