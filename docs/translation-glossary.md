# Translation glossary

This glossary lists the words that have a particular meaning in this app.
A translator, or a drafting tool, follows it so that "frame" is the same
word in all of the app's strings. How to add a language is in
[translating.md](translating.md). Each language has a section of its own
at the end, with its terms; give a drafting tool that section.

In the strings, `%1`, `%2` and so on stand for words the app fills in
as it runs, such as a file name or a number. Keep each one in the
translation, wherever the sentence needs it.

The terms come from the window's menus, buttons and labels, and from the
table behind the Format sidebar (`src/beamer/deck.beamer-format.cppm`), as
of 2026-11-26.

## Kept as they are, in every language

| Term | Why |
|---|---|
| Beamer, TeX, LaTeX, pdfLaTeX, XeLaTeX, LuaLaTeX, TinyTeX, TeX Live, MiKTeX | Names of programs and distributions |
| Beamer Builder | The app's name |
| Theme names: Madrid, Warsaw, metropolis, Execushares… | Names, written exactly as in the deck's `\usetheme` |
| `.sty`, `.tex`, PDF, EPS | File types |
| kpsewhich, repstopdf, bibtex, biber, makeindex | Program names, shown as TeX names them |
| `\today`, `% !TEX program`, option keys (`fragile`, `allowframebreaks`) | Written into decks. The app shows them as tooltips beside the words that describe them |

## The deck and what is in it

| English | Meaning here | Not to be confused with |
|---|---|---|
| deck | One presentation: a root `.tex` file and the files it brings in | A deck of cards; "slide show" is acceptable where the language has no better word |
| frame | One `\begin{frame}…\end{frame}`, the unit the author writes; one frame may make several slides | A picture frame, a window frame |
| slide | One page of the PDF; a frame with overlays makes several | A frame (the source unit) |
| overlay | Showing a frame's content step by step, slide after slide (`\pause`, `<2->`) | A layer drawn on top |
| block | A titled box on a frame (`block`, `alertblock`, `exampleblock`) | A block of text in general |
| column | One of a frame's side-by-side columns (`columns`) | A table column |
| title page | The deck's opening slide, made from the deck's title, author, date… | The title of a frame |
| frame title | The heading of one frame | The deck's title |
| title graphic | A picture on the title page (a logo) | |
| institute | The author's organization, shown on the title page | |
| section, subsection, part | The deck's outline divisions | A section of the window |
| table of contents | The list of sections TeX makes | |
| navigation symbols | The small arrows Beamer draws in a slide's corner | |
| speaker note, note | Text for the presenter, not shown on slides | A remark in general |
| transition | How one slide replaces the next when presenting | |
| alignment | Where a frame's content sits (top, centered) | Text justification |
| label | A frame's name for cross-references (`label=`) | A widget's caption |
| environment | A frame's environment (`environment=`), a TeX term | Surroundings |
| fragile (verbatim) | A frame option needed for verbatim text | Breakable |
| plain | A frame with no headline, footline or sidebars | Plain text |
| squeeze | Tighter vertical spacing (a frame option) | |
| shrink to fit | Scale the frame's content down to fit | |
| break over slides | Continue a long frame on further slides (`allowframebreaks`) | |
| break equations | Allow page breaks inside displayed equations | |
| shape: Standard (4:3), Wide (16:9) | The slides' proportions | Geometric shape |

## How a deck looks

| English | Meaning here | Not to be confused with |
|---|---|---|
| theme | A Beamer theme: the deck's whole look (`\usetheme`) | A desktop or app theme (light, dark) |
| colour theme, font theme, inner theme, outer theme | Beamer's four kinds of partial theme | |
| look | A theme plus its color, font and template choices, as the Theme tab shows them | |
| template | A Beamer template (how one element is drawn), or, in New Deck, a whole starting deck | Two meanings; each string's context tells you which |
| preset | A look the user saved to reuse (My Themes) | A factory setting |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | New Deck's sections | |
| theme's own | The value the theme chose, as opposed to one the deck sets | |
| Bring In a Look | Copy the look of another deck or a PDF into this deck | Import data |
| headline, footline, sidebar (of a slide) | Beamer's areas of a slide | The window's sidebar |

## The window

| English | Meaning here | Not to be confused with |
|---|---|---|
| Format sidebar | The right-hand column of settings for the selection | A slide's sidebar |
| Slide, Deck, Theme (tabs) | What the sidebar acts on: the frame, the whole deck, the deck's look | |
| source pane | The text editor showing the frame's TeX | |
| whole file | The source pane showing the entire file, not one frame | |
| lock frame lines | Keep the frame's opening and closing lines from being edited | |
| Frames list, Files list | The left column's two tabs | |
| problems | The list of TeX's errors and warnings | |
| thumbnail | A small picture of a slide | |
| preview | In New Deck, a theme drawn on a sample deck | Presenting |

## Building and files

| English | Meaning here | Not to be confused with |
|---|---|---|
| build, built | TeX making the PDF from the deck | Constructing software |
| locating | The second, hidden build that maps the PDF back to the source | Finding a file |
| engine | The TeX program a deck is built with | A motor |
| root file | The deck's main `.tex` file | The root folder of a disk |
| unsaved edits | Changes made in the app that are not yet written to the files | |
| autosave | Writing unsaved edits automatically after a while | |
| reload from disk | Read the files again, in the state other programs left them | |
| keep mine | In a conflict, keep the app's edits rather than the file on disk | |
| conflict | A file changed on disk while the app had edits to it | |
| package | A LaTeX package (`.sty`), installed with TeX | A parcel; a software package in general |
| data folder | Where the app keeps settings, presets and the TeX it downloaded | The deck's folder |
| A file per frame, A file per section, One file | How a new deck's source is laid out | |

## Programs a deck may run

| English | Meaning here | Not to be confused with |
|---|---|---|
| programs this deck may run | The deck's level: none, TeX's safe list, any program | Programs installed on the computer |
| TeX's safe list | The programs TeX itself allows in its restricted mode | A list the user made |
| any program | The deck may run any command, as the user | |
| allow | Give the open deck a level. The app remembers it for that deck only | Permit in general, or for all decks |


## Spanish (es)

A first draft, 2026-12-08, by machine (Claude). No Spanish speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_es.ts` is unfinished until one does.

- One Spanish for Spain and Latin America: no regional words (*archivo*,
  not *fichero*; *app*).
- Commands, menu items and buttons in the infinitive (*Abrir…*,
  *Guardar*, *Presentar*), as macOS and Windows write them in Spanish.
- The user is *tú* (*¿Quieres guardar…?*), as macOS and Windows do.
- Sentence case everywhere: *Descargar TeX por mí*, not *Descargar TeX Por
  Mí*.
- Opening *¿* and *¡*.

| English | Spanish | Note |
|---|---|---|
| deck | presentación | |
| frame | marco | Beamer's frame; never *diapositiva* |
| slide | diapositiva | |
| overlay | superposición | |
| block | bloque | |
| column | columna | |
| title page | portada | |
| frame title | título del marco | |
| title graphic | imagen de portada | |
| institute | institución | |
| section, subsection, part | sección, subsección, parte | |
| table of contents | índice | |
| navigation symbols | símbolos de navegación | |
| speaker note | nota del orador | |
| transition | transición | |
| alignment | alineación | |
| label | etiqueta | |
| environment | entorno | |
| fragile | frágil | |
| plain | simple | |
| squeeze | compactar | |
| shrink to fit | reducir para que quepa | |
| break over slides | continuar en varias diapositivas | |
| break equations | dividir ecuaciones | |
| shape: Standard (4:3), Wide (16:9) | formato: Estándar (4:3), Panorámico (16:9) | |
| theme | tema | |
| colour theme, font theme, inner theme, outer theme | tema de colores, tema de fuentes, tema interior, tema exterior | |
| look | aspecto | |
| template | plantilla | |
| preset | preajuste | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Mis temas, Los de Beamer, Temas populares, Incluidos en la app, Presentaciones completas | |
| theme's own | del tema | |
| Bring In a Look | Traer un aspecto | |
| headline, footline, sidebar | cabecera, pie, barra lateral | |
| Format sidebar | barra lateral Formato | |
| Slide, Deck, Theme (tabs) | Diapositiva, Presentación, Tema | |
| source pane | panel del código | |
| whole file | archivo completo | |
| lock frame lines | bloquear las líneas del marco | |
| Frames list, Files list | Marcos, Archivos | |
| problems | problemas | |
| thumbnail | miniatura | |
| preview | vista previa | |
| build, built (verb) | compilar, compilado | What Spanish TeX users say |
| a build (noun) | una compilación | |
| locating | localización | |
| engine | motor | |
| root file | archivo principal | |
| unsaved edits | cambios sin guardar | |
| autosave | guardado automático | |
| reload from disk | volver a cargar del disco | |
| keep mine | conservar los míos | |
| conflict | conflicto | |
| package | paquete | |
| data folder | carpeta de datos | |
| A file per frame, A file per section, One file | Un archivo por marco, Un archivo por sección, Un solo archivo | |
| programs this deck may run | programas que esta presentación puede ejecutar | |
| TeX's safe list | lista segura de TeX | |
| any program | cualquier programa | |
| allow | permitir | |
| present, presenter view | presentar, vista del presentador | |
| Settings | Ajustes | macOS's word |

## French (fr)

A first draft, 2026-12-10, by machine (Claude). No French speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_fr.ts` is unfinished until one does.

- One French for France, Belgium, Switzerland and Canada: standard
  vocabulary as Apple's and Microsoft's French interfaces use it (*app*,
  *Réglages*, *Enregistrer*).
- Commands, menu items and buttons in the infinitive (*Ouvrir…*,
  *Enregistrer*, *Présenter*), as macOS and Windows write them in French.
  Progress messages are nouns (*Compilation…*, *Ouverture de %1…*).
- The user is *vous* (*vos modifications*, imperatives *modifiez*,
  *choisissez*). Questions in dialogs are infinitives, as macOS asks them
  (*Supprimer l'ancienne copie de %2 ?*).
- Sentence case everywhere: *Télécharger TeX pour moi*, not *Télécharger
  TeX Pour Moi*.
- French typography: a no-break space (U+00A0) before *:* *;* *?* *!* and
  *%*, and inside guillemets *« … »*, which replace the English quotation
  marks. `% !TEX program` is written as TeX needs it.
- Messages (the libraries' errors) stay lower-case sentences, as in English.
- Menu shortcuts: *&Fichier, &Édition, &Insertion, &Affichage, A&ller,
  &Présenter, Ai&de*, as Windows names its French menus.

| English | French | Note |
|---|---|---|
| deck | présentation | |
| frame | cadre | Beamer's frame; never *diapositive* |
| slide | diapositive | |
| overlay | superposition | |
| block | bloc | |
| column | colonne | |
| title page | page de titre | |
| frame title | titre du cadre | |
| title graphic | image de la page de titre | |
| institute | institution | |
| section, subsection, part | section, sous-section, partie | |
| table of contents | table des matières | |
| navigation symbols | symboles de navigation | |
| speaker note | note du présentateur | |
| transition | transition | |
| alignment | alignement | |
| label | étiquette | |
| environment | environnement | |
| fragile | fragile | |
| plain | épuré | A frame option (Format sidebar); *Simple* for the Theme tab's plain style |
| squeeze | resserrer | |
| shrink to fit | réduire pour ajuster | |
| break over slides | répartir sur plusieurs diapositives | |
| break equations | couper les équations | |
| shape: Standard (4:3), Wide (16:9) | proportions : Standard (4:3), Large (16:9) | Keynote's words |
| theme | thème | |
| colour theme, font theme, inner theme, outer theme | thème de couleurs, thème de polices, thème intérieur, thème extérieur | |
| look | apparence | |
| template | modèle | |
| preset | préréglage | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Mes thèmes, Thèmes de Beamer, Thèmes populaires, Inclus avec l'app, Présentations complètes | |
| theme's own | selon le thème; short: du thème | |
| Bring In a Look | Reprendre une apparence | Not *importer*, which is for data |
| headline, footline, sidebar | en-tête, pied de page, barre latérale | |
| Format sidebar | barre latérale Format | |
| Slide, Deck, Theme (tabs) | Diapositive, Présentation, Thème | |
| source pane | volet du code | |
| source (a frame's TeX) | code source | |
| whole file | fichier entier | |
| lock frame lines | verrouiller les lignes du cadre | |
| Frames list, Files list | Cadres, Fichiers | |
| problems | problèmes | |
| thumbnail | vignette | |
| preview | aperçu | |
| build, built (verb) | compiler, compilé | What French TeX users say |
| a build (noun) | une compilation | |
| locating | localisation | |
| engine | moteur | |
| root file | fichier principal | |
| unsaved edits | modifications non enregistrées | |
| edit (verb) | modifier | |
| autosave | enregistrement automatique | |
| reload from disk | recharger depuis le disque | |
| keep mine | garder les miennes | |
| conflict | conflit | |
| package | package | What French LaTeX users say; *extension* is the purist's word |
| data folder | dossier de données | |
| A file per frame, A file per section, One file | Un fichier par cadre, Un fichier par section, Un seul fichier | |
| programs this deck may run | programmes que cette présentation peut exécuter | |
| TeX's safe list | liste sûre de TeX | |
| any program | n'importe quel programme | |
| allow | autoriser | |
| present, presenter view | présenter, vue Présentateur | |
| handout | polycopié | |
| typeset | composer | |
| font | police | |
| Settings | Réglages | macOS's word |

## German (de)

A first draft, 2026-12-10, by machine (Claude). No German speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_de.ts` is unfinished until one does.

- The user is *Sie* (*Möchten Sie …?*, *Wählen Sie zuerst einen Frame
  aus*), as macOS and Windows do in German. Short hints may use the bare
  infinitive (*Klicken, um eine zu öffnen*).
- Commands, menu items and buttons in the infinitive (*Öffnen…*,
  *Speichern*, *Frame löschen…*, *Präsentieren*); progress in the passive
  or with a verbal noun (*TeX wird heruntergeladen…*, *Kompilieren…*).
- German capitalization: nouns capitalized, everything else in sentence
  case; no English Title Case (*Lizenzen von Drittanbietern…*).
- German quotation marks „…“ around names and labels.
- *Speichern* (as Windows and current macOS apps write it), not *Sichern*.
- Menus use Windows' German names: *Datei*, *Bearbeiten*, *Einfügen*,
  *Ansicht*, *Gehe zu*, *Präsentieren*, *Hilfe*.
- Beamer's own vocabulary as German TeX users speak it: *Frame*, *Theme*,
  *Overlay*, *Engine*, *kompilieren* (der Frame, das Theme, die Engine).
- `Messages` start lower-case, as in English, except where a German noun
  begins them.

| English | German | Note |
|---|---|---|
| deck | Präsentation | |
| frame | Frame (der, die Frames) | Beamer's frame; never *Folie* |
| slide | Folie | |
| overlay | Overlay | |
| block | Block | |
| column | Spalte | |
| title page | Titelseite | |
| frame title | Frame-Titel | |
| title graphic | Titelgrafik | |
| institute | Institut | |
| section, subsection, part | Abschnitt, Unterabschnitt, Teil | |
| table of contents | Inhaltsverzeichnis | |
| navigation symbols | Navigationssymbole | |
| speaker note, note | Notiz | Presenter view: *Notizen* |
| transition | Übergang | |
| alignment | Ausrichtung | |
| label | Label | The `label=` key; not *Beschriftung* |
| environment | Umgebung | |
| fragile (verbatim) | Fragil (verbatim) | |
| plain | Schlicht | |
| squeeze | Gestaucht | |
| shrink to fit | Verkleinern, bis es passt | |
| break over slides | Über mehrere Folien umbrechen | |
| break equations | Gleichungen umbrechen | |
| shape: Standard (4:3), Wide (16:9) | Seitenverhältnis: Standard (4:3), Breit (16:9) | |
| theme | Theme (das, die Themes) | Beamer theme; *Thema* is the PDF's subject field |
| colour theme, font theme, inner theme, outer theme | Farbtheme, Schrifttheme, inneres Theme, äußeres Theme | Theme tab labels: *Farben*, *Schriften*, *Inneres*, *Äußeres* |
| look | Erscheinungsbild | |
| template | Vorlage | |
| preset | Voreinstellung | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Meine Themes, Von Beamer, Beliebte Themes, In der App enthalten, Ganze Präsentationen | |
| theme's own | vom Theme | Pop-up: *Vom Theme*, shut: *Theme* |
| Bring In a Look | Erscheinungsbild übernehmen | |
| headline, footline, sidebar | Kopfzeile, Fußzeile, Seitenleiste | Theme tab: *Kopf*, *Fuß* |
| Format sidebar | Seitenleiste „Format“ | |
| Slide, Deck, Theme (tabs) | Folie, Präsentation, Theme | |
| source pane | Quelltextbereich | *Quelltext* for the source itself |
| whole file | Ganze Datei | |
| lock frame lines | Frame-Zeilen sperren | |
| Frames list, Files list | Frames, Dateien | |
| problems | Probleme | |
| thumbnail | Miniatur | |
| preview | Vorschau | |
| build, built (verb) | kompilieren, kompiliert | What German TeX users say |
| a build (noun) | Kompilierung | |
| locating | Zuordnung, zuordnen | |
| engine | Engine (die) | |
| root file | Hauptdatei | |
| unsaved edits | nicht gespeicherte Änderungen | |
| autosave | automatisches Speichern | |
| reload from disk | Vom Datenträger neu laden | |
| keep mine | Meine behalten | |
| conflict | Konflikt | |
| package | Paket | |
| data folder | Datenordner | |
| A file per frame, A file per section, One file | Eine Datei pro Frame, Eine Datei pro Abschnitt, Eine einzige Datei | |
| programs this deck may run | Programme, die diese Präsentation ausführen darf | |
| TeX's safe list | sichere Liste von TeX | |
| any program | jedes Programm | |
| allow | erlauben | |
| present, presenter view | präsentieren, Referentenansicht | Presenter view's tab: *Referent* |
| Settings | Einstellungen | |

## Russian (ru)

A first draft, 2026-12-10, by machine (Claude). No Russian speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_ru.ts` is unfinished until one does.

- The user is *вы*, lower case, as current macOS and Windows write it;
  instructions in the imperative (*Выберите фрейм*, *Щёлкните…*).
- Commands, menu items and buttons in the perfective infinitive
  (*Открыть…*, *Сохранить*, *Удалить фрейм…*), as macOS and Windows do.
- Sentence case everywhere: *Начать с этого слайда*, not *Начать С Этого
  Слайда*.
- Quotation marks are «ёлочки»; names of menu items and buttons quoted
  in sentences go in «» (*«Файл ▸ Открыть…»*).
- *ё* is written (*всё*, *её*, *свёрстанные*).
- Download is *скачать*, not *загрузить* (kept for *загрузить заново с
  диска*, reload).
- Build is *компилировать / компиляция*, as Russian TeX users say;
  *сборка* is not used.
- Plural forms: one (1, 21…), few (2–4, 22–24…), many (0, 5–20…), with
  the noun agreeing (*%n слайд*, *%n слайда*, *%n слайдов*).
- Shortcut letters in the menu bar: &Файл, &Правка, &Вставка, В&ид,
  П&ереход, По&каз, &Справка.

| English | Russian | Note |
|---|---|---|
| deck | презентация | |
| frame | фрейм | Beamer's frame; never *слайд* |
| slide | слайд | |
| overlay | наложение | |
| block | блок | |
| column | колонка | Beamer's `columns`; a table's column is *столбец* |
| title page | титульная страница | |
| frame title | заголовок фрейма | |
| title graphic | изображение титульной страницы | |
| institute | организация | |
| section, subsection, part | раздел, подраздел, часть | |
| table of contents | содержание | |
| navigation symbols | символы навигации | |
| speaker note, note | заметка докладчика, заметка | |
| transition | переход | |
| alignment | выравнивание | |
| label | метка | |
| environment | окружение | The TeX term |
| fragile (verbatim) | хрупкий (verbatim) | |
| plain | без оформления | Frame option; a plain bullet style in the Theme tab is *простой* |
| squeeze | сжать по вертикали | |
| shrink to fit | уменьшить, чтобы уместилось | |
| break over slides | продолжать на следующих слайдах | |
| break equations | разрывать формулы | |
| shape: Standard (4:3), Wide (16:9) | соотношение сторон: Стандартный (4:3), Широкий (16:9) | |
| theme | тема | |
| colour theme, font theme, inner theme, outer theme | цветовая тема, шрифтовая тема, внутренняя тема, внешняя тема | Shown as *Цвета*, *Шрифты*, *Внутренняя*, *Внешняя* in the Theme tab |
| look | оформление | |
| template | шаблон | |
| preset | набор настроек | As macOS's print dialog says |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Мои темы, Темы Beamer, Популярные темы, В комплекте с приложением, Готовые презентации | |
| theme's own | как в теме | Short form *Из темы* |
| Bring In a Look | Перенести оформление | |
| headline, footline, sidebar | верхний колонтитул, нижний колонтитул, боковая панель | |
| Format sidebar | боковая панель «Формат» | |
| Slide, Deck, Theme (tabs) | Слайд, Презентация, Тема | |
| source pane | панель исходного кода | *Исходный код* as a heading |
| whole file | весь файл | |
| lock frame lines | заблокировать строки фрейма | |
| Frames list, Files list | Фреймы, Файлы | |
| problems | проблемы | |
| thumbnail | миниатюра | |
| preview | предпросмотр | |
| build, built (verb) | компилировать, скомпилировано | What Russian TeX users say |
| a build (noun) | компиляция | |
| locating | сопоставление | *щелчки нельзя сопоставить с кодом* |
| engine | движок | |
| root file | главный файл | |
| unsaved edits | несохранённые изменения | |
| autosave | автосохранение | |
| reload from disk | загрузить заново с диска | |
| keep mine | оставить мои | |
| conflict | конфликт | |
| package | пакет | |
| data folder | папка данных | |
| A file per frame, A file per section, One file | Файл на каждый фрейм, Файл на каждый раздел, Один файл | |
| programs this deck may run | программы, которые может запускать презентация | |
| TeX's safe list | безопасный список TeX | |
| any program | любые программы | |
| allow | разрешить | |
| present, presenter view | показ (меню), докладчик | *Показать*, *Обновить показ* |
| Settings | Настройки | macOS's word |

## Simplified Chinese (zh_CN)

A first draft, 2026-12-10, by machine (Claude). No Chinese speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_zh_CN.ts` is unfinished until one does.

- Simplified characters, mainland usage. Where macOS and Windows differ,
  the more widely used mainland word: *保存* (not *存储*), *视图* for the
  View menu (not *显示*), *点击*/*双击* (not *点按*/*连按*), *选择* (not *选取*).
- Neutral address, as macOS does: most sentences have no pronoun;
  where one is needed, *你* (not *您*). Questions in dialogs as *要……吗？*
  (*要删除第 %1 帧“%2”吗？*).
- Menu items and buttons as bare verb phrases (*打开…*, *新建演示文稿…*,
  *导出幻灯片*). The shortcut letter goes after the word in brackets, as
  Windows writes it, before any `…`: *打开(&O)…*.
- Full-width punctuation in sentences (，。：；（）“”); ASCII kept inside
  placeholders, code, file filters (`PDF (*.pdf)`) and `rgb(…)`.
- A space between Chinese and Latin letters, digits or placeholders
  (*使用 XeLaTeX 编译*, *%n 个错误*), as Apple's Chinese does; none
  before full-width punctuation.
- Progress: *正在编译…*; done: *已编译*; ordinal places as *第 %1 帧*,
  *第 %1 页*, *第 %1 遍* (a TeX pass).
- Font sizes (Tiny … Hugest): 极小, 更小, 脚注, 小, 正常, 大, 较大, 更大,
  很大, 极大.

| English | Simplified Chinese | Note |
|---|---|---|
| deck | 演示文稿 | |
| frame | 帧 | Beamer's frame, as Chinese Beamer guides call it; never *幻灯片*. "Frame %1" is *第 %1 帧* |
| slide | 幻灯片 | Counted with 张 |
| overlay | 覆盖 | *覆盖设置*, *覆盖规范* (overlay specification) |
| block | 块 | |
| column | 栏 | *分栏* for Columns (the environment, the Insert item) |
| title page | 标题页 | |
| frame title | 帧标题 | |
| title graphic | 标题页图片 | |
| institute | 机构 | |
| section, subsection, part | 节、小节、部分 | subsubsection: 小小节 |
| table of contents | 目录 | |
| navigation symbols | 导航符号 | |
| speaker note, note | 演讲者备注, 备注 | |
| transition | 过渡 | *过渡效果* in sentences; Keynote's word |
| alignment | 对齐 | |
| label | 标签 | |
| environment | 环境 | |
| fragile (verbatim) | 脆弱（逐字环境） | |
| plain | 朴素 | |
| squeeze | 紧缩 | |
| shrink to fit | 缩小以适应 | |
| break over slides | 跨多张幻灯片 | |
| break equations | 拆分公式 | |
| shape: Standard (4:3), Wide (16:9) | 宽高比：标准（4:3）、宽屏（16:9） | |
| theme | 主题 | PDF metadata "Subject" is *主旨*, to keep 主题 for theme |
| colour theme, font theme, inner theme, outer theme | 颜色主题、字体主题、内部主题、外部主题 | |
| look | 外观 | |
| template | 模板 | |
| preset | 预设 | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | 我的主题、Beamer 自带、热门主题、随应用附带、完整演示文稿 | |
| theme's own | 主题自带 | Short form in a narrow pop-up: *主题*; in colour tooltips *主题默认* |
| Bring In a Look | 引入外观 | Kept apart from Import… (*导入…*) |
| headline, footline, sidebar | 页眉、页脚、侧边栏 | |
| Format sidebar | “格式”边栏 | |
| Slide, Deck, Theme (tabs) | 幻灯片、演示文稿、主题 | |
| source pane | 源代码面板 | source: 源代码 |
| whole file | 整个文件 | |
| lock frame lines | 锁定帧首尾行 | |
| Frames list, Files list | 帧、文件 | |
| problems | 问题 | |
| thumbnail | 缩略图 | |
| preview | 预览 | |
| build, built (verb) | 编译, 已编译 | What Chinese TeX users say |
| a build (noun) | 编译结果 | "the last good build": 上次成功的编译结果 |
| locating | 定位 | |
| engine | 引擎 | |
| root file | 主文件 | |
| preamble | 导言区 | The usual Chinese LaTeX term |
| unsaved edits | 未保存的编辑 | |
| autosave | 自动保存 | |
| reload from disk | 从磁盘重新载入 | |
| keep mine | 保留我的版本 | |
| conflict | 冲突 | |
| package | 宏包 | The Chinese LaTeX term; never *软件包* |
| data folder | 数据文件夹 | |
| A file per frame, A file per section, One file | 每帧一个文件、每节一个文件、单个文件 | |
| programs this deck may run | 此演示文稿可运行的程序 | |
| TeX's safe list | TeX 安全列表 | |
| any program | 任意程序 | |
| allow | 允许 | |
| present, presenter view | 演示, 演讲者视图 | |
| Settings | 设置 | |

## Japanese (ja)

A first draft, 2026-12-10, by machine (Claude). No Japanese speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_ja.ts` is unfinished until one does.

- Neutral, as macOS writes Japanese: sentences in です/ます
  (*保存しますか？*, *見つかりません*); requests as 〜してください. The
  libraries' `Messages` keep their terse tone in ます form, with no closing
  。 where the English has no full stop.
- Menu items and buttons as macOS writes them: a noun or the dictionary
  form of a verb (*開く…*, *保存*, *書き出す…*, *取り消す*), "verb the
  object" as *〜を表示*, *〜を削除*, *〜を使用*.
- Shortcut letters as Windows writes them: the source's letter in brackets
  after the word, *ファイル(&F)*, *設定(&T)…*.
- Full-width punctuation in Japanese text (、。：？「」); half-width
  parentheses with a space before them in labels (*ワイド (16:9)*,
  *デフォルト (11pt)*), as macOS does. `Messages` use a half-width
  `: ` before a value, as the libraries do.
- A half-width space between Japanese and Latin words, numbers given as
  placeholders, and file names (*TeX をダウンロード*, *%1 を開いています…*).
- Menu and window names quoted inside sentences with 「」
  (*「表示 ▸ フレーム行をロック」*); names of presets and Beamer colors
  with “” as macOS does (*プリセット“%1”*).
- Katakana for established loanwords (*テーマ*, *プリセット*,
  *トランジション*); established Japanese LaTeX words where there are
  ones (*組版*, *環境*, *プリアンブル*, *数式*).
- Counts with counters: *%n 個のファイル*, *スライド %n 枚*,
  *%n 件のエラー*. Japanese has one plural form.

| English | Japanese | Note |
|---|---|---|
| deck | プレゼンテーション | As Keynote; never スライド |
| frame | フレーム | Beamer's frame; never スライド |
| slide | スライド | |
| overlay | オーバーレイ | |
| block | ブロック | |
| column, columns | 段, 段組み | Insert ▸ Columns is 段組み |
| title page | タイトルページ | |
| frame title | フレームタイトル | |
| title graphic | タイトル画像 | |
| institute | 所属 | |
| section, subsection, part | セクション, サブセクション, パート | |
| table of contents | 目次 | |
| navigation symbols | ナビゲーション記号 | |
| speaker note, note | 発表者ノート, ノート | The app says ノート |
| transition | トランジション | As Keynote |
| alignment | 配置 | |
| label | ラベル | |
| environment | 環境 | |
| fragile (verbatim) | verbatim 対応 (fragile) | The key kept in brackets; no Japanese word in use |
| plain | プレーン | |
| squeeze | 詰める | |
| shrink to fit | 縮小して収める | |
| break over slides | 複数のスライドに分割 | |
| break equations | 数式を分割 | |
| shape: Standard (4:3), Wide (16:9) | 縦横比: 標準 (4:3), ワイド (16:9) | As Keynote |
| theme | テーマ | |
| colour theme, font theme, inner theme, outer theme | カラーテーマ, フォントテーマ, インナーテーマ, アウターテーマ | The Theme tab's labels: 色, フォント, インナー, アウター |
| look | スタイル | Not 外観, macOS's word for light and dark |
| template | テンプレート | |
| preset | プリセット | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | マイテーマ, Beamer 標準, 人気のテーマ, アプリに付属, プレゼンテーション一式 | |
| theme's own | テーマのまま | Short form: テーマ |
| Bring In a Look | スタイルを取り込む | |
| headline, footline, sidebar | ヘッドライン, フットライン, サイドバー | The Theme tab's Head, Foot too |
| Format sidebar | フォーマットサイドバー | |
| Slide, Deck, Theme (tabs) | スライド, プレゼンテーション, テーマ | |
| source pane | ソースパネル | |
| whole file | ファイル全体 | |
| lock frame lines | フレーム行をロック | |
| Frames list, Files list | フレーム, ファイル | |
| problems | 問題 | |
| thumbnail | サムネール | |
| preview | プレビュー | |
| build, built (verb) | ビルドする, ビルド済み | Status: ビルドしています… |
| a build (noun) | ビルド | |
| typeset | 組版 | Kept apart from build |
| locating | 位置の特定 | |
| engine | エンジン | |
| root file | ルートファイル | |
| unsaved edits | 未保存の編集 | |
| autosave | 自動保存 | |
| reload from disk | ディスクから再読み込み | |
| keep mine | 自分の変更を残す | |
| conflict | 競合 | |
| package | パッケージ | |
| data folder | データフォルダ | |
| A file per frame, A file per section, One file | フレームごとに1ファイル, セクションごとに1ファイル, 1つのファイル | |
| programs this deck may run | このプレゼンテーションが実行できるプログラム | |
| TeX's safe list | TeX の安全リスト | |
| any program | 任意のプログラム | |
| allow | 許可 | |
| present, presenter view | 発表, 発表者ビュー | Present menu: 発表(&P) |
| export | 書き出す | macOS's word |
| default | デフォルト | |
| Settings | 設定 | |

## Brazilian Portuguese (pt_BR)

A first draft, 2026-12-11, by machine (Claude). No Brazilian Portuguese
speaker has reviewed these terms or the translation yet; every word in
`beamer-builder_pt_BR.ts` is unfinished until one does.

- Brazilian vocabulary and spelling as Apple's and Microsoft's pt-BR
  interfaces use it: *arquivo*, *tela*, *salvar*, *baixar* (download),
  *app* (masculine: *o app*, *deste app*), *Ajustes*.
- Commands, menu items and buttons in the infinitive (*Abrir…*, *Salvar*,
  *Apagar quadro…*, *Apresentar*); progress in the gerund (*Compilando…*,
  *Abrindo %1…*); done states as participles (*Slides exportados para %1.*).
- The user is *você*, mostly left implicit; instructions in the imperative
  (*Selecione um quadro primeiro*, *Clique duas vezes*). Questions in dialogs
  as infinitives, as macOS asks them (*Remover a cópia antiga de %2?*).
- Sentence case everywhere: *Baixar o TeX para mim*, not *Baixar o TeX Para
  Mim*.
- Program names take the article in running text, as Brazilians write them
  (*o TeX*, *o pdfLaTeX*, *o macOS*, *o ctex*); not in buttons such as
  *Compilar com XeLaTeX*.
- `Messages` stay lower-case fragments, as in English.
- Delete is *Apagar* (macOS's word), Remove is *Remover*.
- Menu shortcuts: *&Arquivo, &Editar, &Inserir, &Visualizar, I&r,
  A&presentar, Aj&uda*. In File, *Re&carregar do disco* and *Aj&ustes…*;
  in Help, *&Sobre o Beamer Builder*.

| English | Brazilian Portuguese | Note |
|---|---|---|
| deck | apresentação | |
| frame | quadro | Beamer's frame, as Brazilian Beamer guides call it; never *slide* |
| slide | slide (o, os slides) | As PowerPoint and Keynote say in Brazil |
| overlay | sobreposição | |
| block | bloco | HTTP *chunk* is *trecho*, to keep *bloco* for Beamer |
| column | coluna | |
| title page | página de título | |
| frame title | título do quadro | |
| title graphic | imagem da página de título | |
| institute | instituição | |
| section, subsection, part | seção, subseção, parte | subsubsection: subsubseção |
| table of contents | sumário | The Brazilian word; *índice* is an index |
| navigation symbols | símbolos de navegação | |
| speaker note, note | nota do apresentador, nota | |
| transition | transição | |
| alignment | alinhamento | |
| label | rótulo | |
| environment | ambiente | |
| fragile (verbatim) | Frágil (verbatim) | |
| plain | simples | Both the frame option and the Theme tab's plain style |
| squeeze | compactar | |
| shrink to fit | reduzir para caber | |
| break over slides | continuar em vários slides | |
| break equations | quebrar equações | |
| shape: Standard (4:3), Wide (16:9) | proporção: Padrão (4:3), Panorâmico (16:9) | |
| theme | tema | |
| colour theme, font theme, inner theme, outer theme | tema de cores, tema de fontes, tema interno, tema externo | Theme tab: *Cores*, *Fontes*, *Interno*, *Externo* |
| look | aparência | |
| template | modelo | |
| preset | predefinição | macOS's word (print dialog) |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Meus temas, Do Beamer, Temas populares, Incluídos no app, Apresentações completas | |
| theme's own | do próprio tema | Short form: *Do tema* |
| Bring In a Look | Trazer uma aparência | Kept apart from Import… (*Importar…*) |
| headline, footline, sidebar | cabeçalho, rodapé, barra lateral | |
| Format sidebar | barra lateral Formato | |
| Slide, Deck, Theme (tabs) | Slide, Apresentação, Tema | |
| source pane | painel do código | source: *código* |
| whole file | arquivo inteiro | |
| lock frame lines | bloquear linhas do quadro | |
| Frames list, Files list | Quadros, Arquivos | |
| problems | problemas | |
| thumbnail | miniatura | |
| preview | pré-visualização | |
| build, built (verb) | compilar, compilado | What Brazilian TeX users say |
| a build (noun) | compilação | "the last good build": *a última compilação boa* |
| pass (of TeX) | passagem | |
| typeset | compor, composto | Kept apart from build |
| locating | localizar, localização | |
| engine | motor | |
| root file | arquivo principal | |
| preamble | preâmbulo | |
| unsaved edits | alterações não salvas | |
| autosave | salvamento automático | |
| reload from disk | recarregar do disco | |
| keep mine | manter as minhas | |
| conflict | conflito | |
| package | pacote | |
| data folder | pasta de dados | |
| A file per frame, A file per section, One file | Um arquivo por quadro, Um arquivo por seção, Um só arquivo | |
| programs this deck may run | programas que esta apresentação pode executar | |
| TeX's safe list | lista segura do TeX | |
| any program | qualquer programa | |
| allow | permitir | |
| present, presenter view | apresentar, visão do apresentador | Presenter view's window: *Apresentador* |
| handout | folheto | |
| font | fonte | Font Book: *Catálogo de Fontes* |
| download | baixar, download | |
| export | exportar | |
| default | padrão | |
| Settings | Ajustes | macOS's word |

## Ukrainian (uk)

A first draft, 2026-12-11, by machine (Claude). No Ukrainian speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_uk.ts` is unfinished until one does.

- Written in Ukrainian of its own, not word for word from the Russian:
  *файл*, *зберегти*, *налаштування*, *застосунок* (the app; *програма*
  is kept for the programs a deck runs).
- The user is *ви*, lower case; instructions in the imperative
  (*Виберіть фрейм*, *Клацніть…*).
- Commands, menu items and buttons in the perfective infinitive
  (*Відкрити…*, *Зберегти*, *Видалити фрейм…*).
- Sentence case everywhere: *Почати з цього слайда*.
- Quotation marks are «ялинки»; names of menu items and buttons quoted
  in sentences go in «» (*«Файл ▸ Відкрити…»*).
- The apostrophe is ʼ (U+02BC), as macOS's Ukrainian writes it: *памʼять*,
  *зʼєднання*, *обʼєкт*.
- Download is *завантажити*; reload is *завантажити знову з диска*. A
  button of macOS's own is quoted as macOS words it: Font Book (*Книга
  шрифтів*) has *Викачати*.
- Build is *компілювати / компіляція*, as Ukrainian TeX users say.
- Plural forms: one (1, 21…), few (2–4, 22–24…), many (0, 5–20…), with
  the noun agreeing (*%n слайд*, *%n слайди*, *%n слайдів*).
- Shortcut letters in the menu bar: &Файл, &Редагування, &Вставлення,
  В&игляд, П&ерехід, По&каз, &Довідка.

| English | Ukrainian | Note |
|---|---|---|
| deck | презентація | |
| frame | фрейм | Beamer's frame; never *слайд*. Genitive *фрейму* |
| slide | слайд | Genitive *слайда* |
| overlay | накладання | |
| block | блок | |
| column | колонка | Beamer's `columns`; a table's column is *стовпець* |
| title page | титульна сторінка | |
| frame title | заголовок фрейму | |
| title graphic | зображення титульної сторінки | |
| institute | організація | |
| section, subsection, part | розділ, підрозділ, частина | |
| table of contents | зміст | |
| navigation symbols | символи навігації | |
| speaker note, note | нотатка доповідача, нотатка | |
| transition | перехід | |
| alignment | вирівнювання | |
| label | мітка | |
| environment | оточення | The TeX term |
| fragile (verbatim) | крихкий (verbatim) | |
| plain | без оформлення | Frame option; a plain bullet style in the Theme tab is *простий* |
| squeeze | стиснути по вертикалі | |
| shrink to fit | зменшити, щоб умістилося | |
| break over slides | продовжувати на наступних слайдах | |
| break equations | розривати формули | |
| shape: Standard (4:3), Wide (16:9) | співвідношення сторін: Стандартний (4:3), Широкий (16:9) | |
| theme | тема | |
| colour theme, font theme, inner theme, outer theme | колірна тема, шрифтова тема, внутрішня тема, зовнішня тема | Shown as *Кольори*, *Шрифти*, *Внутрішня*, *Зовнішня* in the Theme tab |
| look | оформлення | |
| template | шаблон | |
| preset | набір налаштувань | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Мої теми, Теми Beamer, Популярні теми, Разом із застосунком, Готові презентації | |
| theme's own | як у темі | Short form *З теми* |
| Bring In a Look | Перенести оформлення | |
| headline, footline, sidebar | верхній колонтитул, нижній колонтитул, бічна панель | |
| Format sidebar | бічна панель «Формат» | |
| Slide, Deck, Theme (tabs) | Слайд, Презентація, Тема | |
| source pane | панель вихідного коду | *Вихідний код* as a heading |
| whole file | увесь файл | |
| lock frame lines | заблокувати рядки фрейму | |
| Frames list, Files list | Фрейми, Файли | |
| problems | проблеми | |
| thumbnail | мініатюра | |
| preview | попередній перегляд | |
| build, built (verb) | компілювати, скомпільовано | |
| a build (noun) | компіляція | |
| typeset | верстати, зверстаний | Kept apart from build |
| locating | зіставлення | |
| engine | рушій | |
| root file | головний файл | |
| preamble | преамбула | |
| unsaved edits | незбережені зміни | |
| autosave | автозбереження | |
| reload from disk | завантажити знову з диска | |
| keep mine | залишити мої | |
| conflict | конфлікт | |
| package | пакет | |
| data folder | папка даних | |
| A file per frame, A file per section, One file | Файл на кожен фрейм, Файл на кожен розділ, Один файл | |
| programs this deck may run | програми, які може запускати презентація | |
| TeX's safe list | безпечний список TeX | |
| any program | будь-які програми | |
| allow | дозволити | |
| present, presenter view | показ (меню), доповідач | *Показати*, *Оновити показ* |
| handout | роздатковий матеріал | |
| font | шрифт | |
| export | експортувати | |
| default | типовий | |
| Settings | Налаштування | |

## Korean (ko)

A first draft, 2026-12-11, by machine (Claude). No Korean speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_ko.ts` is unfinished until one does.

- Polite and neutral, as macOS writes Korean: sentences in 합니다/습니다
  (*저장하겠습니까?*, *찾을 수 없습니다*); requests as 〜하십시오. The
  libraries' `Messages` keep their terse tone as plain noun phrases or
  〜함/〜없음, with no closing full stop where the English has none.
- Menu items and buttons as macOS writes them: a noun or a verbal noun
  (*열기…*, *저장*, *내보내기…*, *실행 취소*, *프레임 삭제…*).
- Shortcut letters as Windows writes them: the source's letter in
  brackets after the word, *파일(&F)*, *설정(&T)…*.
- Spacing (띄어쓰기) as standard Korean; a space between Korean and Latin
  words, numbers and file names (*TeX 다운로드*, *%1 여는 중…*).
- Particles after a placeholder or a Latin name are written in both
  forms, as macOS does: *%1을(를)*, *%1이(가)*, *%1은(는)*, *%1(으)로*,
  or the sentence is turned so that none is needed.
- Half-width punctuation, as Korean is written. Menu and window names
  quoted inside sentences with ‘’ (*‘보기 ▸ 프레임 줄 잠그기’*); names
  of presets and Beamer colors with “”.
- Counts with counters after the noun: *파일 %n개*, *슬라이드 %n장*,
  *오류 %n개*. Korean has one plural form.
- Font is *서체*, as macOS says.

| English | Korean | Note |
|---|---|---|
| deck | 프레젠테이션 | As Keynote; never 슬라이드 |
| frame | 프레임 | Beamer's frame; never 슬라이드 |
| slide | 슬라이드 | |
| overlay | 오버레이 | |
| block | 블록 | |
| column, columns | 단, 다단 | Insert ▸ Columns is 다단; a table's column is 열 |
| title page | 제목 페이지 | |
| frame title | 프레임 제목 | |
| title graphic | 제목 이미지 | |
| institute | 소속 | |
| section, subsection, part | 섹션, 하위 섹션, 파트 | |
| table of contents | 목차 | |
| navigation symbols | 탐색 기호 | |
| speaker note, note | 발표자 노트, 노트 | |
| transition | 전환 효과 | As Keynote |
| alignment | 정렬 | |
| label | 레이블 | |
| environment | 환경 | |
| fragile (verbatim) | verbatim 지원 (fragile) | The key kept in brackets |
| plain | 장식 없음 | |
| squeeze | 세로 간격 줄이기 | |
| shrink to fit | 맞게 축소 | |
| break over slides | 여러 슬라이드로 나누기 | |
| break equations | 수식 나누기 | |
| shape: Standard (4:3), Wide (16:9) | 비율: 표준 (4:3), 와이드 (16:9) | |
| theme | 테마 | |
| colour theme, font theme, inner theme, outer theme | 색상 테마, 서체 테마, 내부 테마, 외부 테마 | The Theme tab's labels: 색상, 서체, 내부, 외부 |
| look | 스타일 | |
| template | 템플릿 | |
| preset | 사전 설정 | macOS's word |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | 나의 테마, Beamer 기본, 인기 테마, 앱에 포함됨, 완성된 프레젠테이션 | |
| theme's own | 테마 그대로 | Short form: 테마 |
| Bring In a Look | 스타일 가져오기 | Import… is *불러오기…*, to keep them apart |
| headline, footline, sidebar | 헤드라인, 풋라인, 사이드바 | |
| Format sidebar | 서식 사이드바 | |
| Slide, Deck, Theme (tabs) | 슬라이드, 프레젠테이션, 테마 | |
| source pane | 소스 패널 | |
| whole file | 파일 전체 | |
| lock frame lines | 프레임 줄 잠그기 | A line of text is 줄; 행 is a table's row |
| Frames list, Files list | 프레임, 파일 | |
| problems | 문제 | |
| thumbnail | 썸네일 | |
| preview | 미리보기 | |
| build, built (verb) | 빌드하다, 빌드됨 | Status: 빌드하는 중… |
| a build (noun) | 빌드 | |
| typeset | 조판 | Kept apart from build |
| locating | 위치 찾기 | |
| engine | 엔진 | |
| root file | 루트 파일 | |
| preamble | 프리앰블 | |
| unsaved edits | 저장되지 않은 편집 | |
| autosave | 자동 저장 | |
| reload from disk | 디스크에서 다시 불러오기 | |
| keep mine | 내 편집 유지 | |
| conflict | 충돌 | |
| package | 패키지 | |
| data folder | 데이터 폴더 | |
| A file per frame, A file per section, One file | 프레임마다 파일 하나, 섹션마다 파일 하나, 파일 하나 | |
| programs this deck may run | 이 프레젠테이션이 실행할 수 있는 프로그램 | |
| TeX's safe list | TeX 안전 목록 | |
| any program | 모든 프로그램 | |
| allow | 허용 | |
| present, presenter view | 발표, 발표자 보기 | Present menu: 발표(&P) |
| handout | 유인물 | |
| font | 서체 | macOS's word |
| download | 다운로드 | |
| export | 내보내기 | |
| default | 기본값 | |
| Settings | 설정 | |

## Italian (it)

A first draft, 2026-12-11, by machine (Claude). No Italian speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_it.ts` is unfinished until one does.

- macOS's words where macOS has them [measured, its `.loctable` files]:
  *Apri recenti*, *Salva*, *Esporta…*, *Elimina*, *Duplica*, *Annulla*,
  *Ripristina*, *Impostazioni…*, *Scarica*, *Anteprima*, *Mostra/Nascondi
  barra laterale*, *Dimensioni reali*, *Ingrandisci/Riduci*.
- Commands, menu items and buttons as macOS writes them (*Apri…*,
  *Salva*, *Elimina frame…*); the user is *tu*, as macOS writes Italian
  (*Vuoi ripristinarle?*, *Seleziona un frame*).
- Sentence case everywhere: *Inizia da questa diapositiva*.
- Quotation marks «»; menu paths in them (*«Vista ▸ Blocca righe del
  frame»*).
- Menu bar: *&File, &Modifica, &Inserisci, Vi&sta, &Vai, &Presenta,
  Ai&uto*.
- Plural forms: one, then other (*%n diapositiva*, *%n diapositive*).

| English | Italian | Note |
|---|---|---|
| deck | presentazione | |
| frame | frame (il, i frame) | Beamer's frame, as Italian Beamer guides call it; never *diapositiva* |
| slide | diapositiva | As Keynote |
| overlay | sovrapposizione | |
| block | blocco | |
| column | colonna | |
| title page | pagina del titolo | |
| frame title | titolo del frame | |
| title graphic | immagine del titolo | |
| institute | istituzione | |
| section, subsection, part | sezione, sottosezione, parte | |
| table of contents | indice | |
| navigation symbols | simboli di navigazione | |
| speaker note, note | nota del relatore, nota | |
| transition | transizione | |
| alignment | allineamento | |
| label | etichetta | |
| environment | ambiente | |
| fragile (verbatim) | Fragile (verbatim) | |
| plain | semplice | |
| squeeze | compatta | |
| shrink to fit | riduci per adattare | |
| break over slides | continua su più diapositive | |
| break equations | spezza le equazioni | |
| shape: Standard (4:3), Wide (16:9) | proporzioni: Standard (4:3), Panoramico (16:9) | |
| theme | tema | |
| colour theme, font theme, inner theme, outer theme | tema dei colori, tema dei font, tema interno, tema esterno | Theme tab: *Colori*, *Font*, *Interno*, *Esterno* |
| look | aspetto | |
| template | modello | |
| preset | preimpostazione | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | I miei temi, Di Beamer, Temi popolari, Inclusi nell'app, Presentazioni complete | |
| theme's own | quello del tema | Short form: *Del tema* |
| Bring In a Look | Prendi un aspetto | Kept apart from Import… (*Importa…*) |
| headline, footline, sidebar | intestazione, piè di pagina, barra laterale | |
| Format sidebar | barra laterale Formato | |
| Slide, Deck, Theme (tabs) | Diapositiva, Presentazione, Tema | |
| source pane | pannello del codice | |
| whole file | file intero | |
| lock frame lines | blocca righe del frame | |
| Frames list, Files list | Frame, File | |
| problems | problemi | |
| thumbnail | miniatura | |
| preview | anteprima | |
| build, built (verb) | compilare, compilato | |
| a build (noun) | compilazione | |
| typeset | comporre | Kept apart from build |
| engine | motore | |
| root file | file principale | |
| preamble | preambolo | |
| unsaved edits | modifiche non salvate | |
| autosave | salvataggio automatico | |
| reload from disk | ricarica dal disco | |
| keep mine | mantieni le mie | |
| package | pacchetto | |
| data folder | cartella dei dati | |
| programs this deck may run | programmi che questa presentazione può eseguire | |
| TeX's safe list | elenco sicuro di TeX | |
| allow | consenti | |
| present, presenter view | presenta, vista del relatore | |
| handout | dispensa | |
| font | font | macOS's word; Font Book is *Libro Font* |
| default | predefinito | |
| Settings | Impostazioni | |

## Polish (pl)

A first draft, 2026-12-11, by machine (Claude). No Polish speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_pl.ts` is unfinished until one does.

- macOS's words where macOS has them [measured, its `.loctable` files]:
  *Zachowaj* (Save; not *Zapisz*), *Zachowaj jako…*, *Otwórz ostatnie*,
  *Eksportuj…*, *Usuń*, *Powiel*, *Cofnij*, *Przywróć*, *Ustawienia…*,
  *Pobierz*, *Podgląd*, *Pokaż/Ukryj pasek boczny*, *Wielkość
  rzeczywista*, *Powiększ/Pomniejsz*, *czcionka*.
- Commands, menu items and buttons in the imperative, as macOS writes
  them (*Otwórz…*, *Zachowaj*, *Usuń ramkę…*); the user is addressed
  without a pronoun, impersonally where it reads naturally.
- Sentence case everywhere.
- Quotation marks „…”; menu paths in them (*„Widok ▸ Zablokuj wiersze
  ramki”*).
- Menu bar: *&Plik, &Edycja, &Wstaw, Wido&k, &Idź, P&rezentuj, Pomo&c*.
- Plural forms: one (1), few (2–4, 22–24…, not 12–14), many (0, 5–21,
  25…), the noun agreeing (*%n slajd*, *%n slajdy*, *%n slajdów*).

| English | Polish | Note |
|---|---|---|
| deck | prezentacja | |
| frame | ramka | Beamer's frame, as Polish Beamer guides call it; never *slajd* |
| slide | slajd | |
| overlay | nakładka | |
| block | blok | |
| column | kolumna | |
| title page | strona tytułowa | |
| frame title | tytuł ramki | |
| title graphic | grafika tytułowa | |
| institute | instytucja | |
| section, subsection, part | sekcja, podsekcja, część | |
| table of contents | spis treści | |
| navigation symbols | symbole nawigacji | |
| speaker note, note | notatka prelegenta, notatka | |
| transition | przejście | |
| alignment | wyrównanie | |
| label | etykieta | |
| environment | środowisko | |
| fragile (verbatim) | Krucha (verbatim) | Agrees with *ramka* |
| plain | bez ozdobników | |
| squeeze | ściśnij w pionie | |
| shrink to fit | zmniejsz, aby zmieścić | |
| break over slides | kontynuuj na kolejnych slajdach | |
| break equations | dziel równania | |
| shape: Standard (4:3), Wide (16:9) | proporcje: Standardowe (4:3), Szerokie (16:9) | |
| theme | motyw | |
| colour theme, font theme, inner theme, outer theme | motyw kolorów, motyw czcionek, motyw wewnętrzny, motyw zewnętrzny | Theme tab: *Kolory*, *Czcionki*, *Wewnętrzny*, *Zewnętrzny* |
| look | wygląd | |
| template | szablon | |
| preset | ustawienie wstępne | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Moje motywy, Motywy Beamera, Popularne motywy, Dołączone do aplikacji, Całe prezentacje | |
| theme's own | jak w motywie | Short form: *Z motywu* |
| Bring In a Look | Przenieś wygląd | |
| headline, footline, sidebar | nagłówek, stopka, pasek boczny | |
| Format sidebar | pasek boczny Format | |
| Slide, Deck, Theme (tabs) | Slajd, Prezentacja, Motyw | |
| source pane | panel kodu źródłowego | |
| whole file | cały plik | |
| lock frame lines | zablokuj wiersze ramki | |
| Frames list, Files list | Ramki, Pliki | |
| problems | problemy | |
| thumbnail | miniatura | |
| preview | podgląd | |
| build, built (verb) | kompilować, skompilowano | |
| a build (noun) | kompilacja | |
| typeset | składać, złożony | Kept apart from build |
| engine | silnik | |
| root file | plik główny | |
| preamble | preambuła | |
| unsaved edits | niezachowane zmiany | macOS's *zachowaj* |
| autosave | autozachowywanie | |
| reload from disk | wczytaj ponownie z dysku | |
| keep mine | zostaw moje | |
| package | pakiet | |
| data folder | folder danych | |
| programs this deck may run | programy, które ta prezentacja może uruchamiać | |
| TeX's safe list | bezpieczna lista TeX-a | |
| allow | zezwól | |
| present, presenter view | prezentuj, widok prelegenta | |
| handout | materiały informacyjne | |
| font | czcionka | Font Book is *Album z czcionkami* |
| default | domyślny | |
| Settings | Ustawienia | |

## Swedish (sv)

A first draft, 2026-12-11, by machine (Claude). No Swedish speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_sv.ts` is unfinished until one does.

- macOS's words where macOS has them [measured, its `.loctable` files]:
  the menus *Arkiv*, *Redigera*, *Innehåll* (View), *Fönster*, *Hjälp*;
  *Öppna senaste*, *Spara*, *Exportera…*, *Radera*, *Duplicera*, *Ångra*,
  *Gör om*, *Inställningar…*, *Hämta* (download), *Förhandsvisa*,
  *Visa/Göm sidofältet*, *Verklig storlek*, *Zooma in/ut*, *typsnitt*.
- Commands, menu items and buttons in the imperative (*Öppna…*, *Spara*,
  *Radera ram…*); the user is *du*, lower case.
- Sentence case everywhere.
- Quotation marks ”…”; menu paths in them (*”Innehåll ▸ Lås ramens
  rader”*).
- Menu bar: *&Arkiv, &Redigera, In&foga, I&nnehåll, &Gå, &Presentera,
  &Hjälp*.
- Plural forms: one, then other (*%n bild*, *%n bilder*).
- A space before the percent sign: *%2 %*.
- A slide is *bild*, as Keynote and PowerPoint say in Swedish. A picture
  file is *bild* too; where the two could be confused, a picture is
  *bildfil*.

| English | Swedish | Note |
|---|---|---|
| deck | presentation | |
| frame | ram | Beamer's frame; never *bild* |
| slide | bild | |
| overlay | överlägg | |
| block | block | |
| column | kolumn | |
| title page | titelsida | |
| frame title | ramrubrik | |
| title graphic | titelbild | |
| institute | organisation | |
| section, subsection, part | avsnitt, underavsnitt, del | |
| table of contents | innehållsförteckning | |
| navigation symbols | navigeringssymboler | |
| speaker note, note | talaranteckning, anteckning | |
| transition | övergång | |
| alignment | justering | |
| label | etikett | |
| environment | miljö | |
| fragile (verbatim) | Ömtålig (verbatim) | |
| plain | enkel | |
| squeeze | tätare | |
| shrink to fit | förminska så att det får plats | |
| break over slides | fortsätt på flera bilder | |
| break equations | bryt ekvationer | |
| shape: Standard (4:3), Wide (16:9) | format: Standard (4:3), Bred (16:9) | |
| theme | tema | |
| colour theme, font theme, inner theme, outer theme | färgtema, typsnittstema, inre tema, yttre tema | Theme tab: *Färger*, *Typsnitt*, *Inre*, *Yttre* |
| look | utseende | |
| template | mall | |
| preset | förval | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Mina teman, Beamers egna, Populära teman, Ingår i appen, Hela presentationer | |
| theme's own | temats eget | Short form: *Temats* |
| Bring In a Look | Hämta ett utseende | Kept apart from Import… (*Importera…*) |
| headline, footline, sidebar | sidhuvud, sidfot, sidofält | |
| Format sidebar | sidofältet Format | |
| Slide, Deck, Theme (tabs) | Bild, Presentation, Tema | |
| source pane | källkodspanel | |
| whole file | hela filen | |
| lock frame lines | lås ramens rader | |
| Frames list, Files list | Ramar, Filer | |
| problems | problem | |
| thumbnail | miniatyr | |
| preview | förhandsvisning | |
| build, built (verb) | kompilera, kompilerad | |
| a build (noun) | kompilering | |
| typeset | sätta, satt | Kept apart from build |
| engine | motor | |
| root file | huvudfil | |
| preamble | preambel | |
| unsaved edits | osparade ändringar | |
| autosave | autospara | |
| reload from disk | läs in från disk igen | |
| keep mine | behåll mina | |
| package | paket | |
| data folder | datamapp | |
| programs this deck may run | program som presentationen får köra | |
| TeX's safe list | TeX:s säkra lista | |
| allow | tillåt | |
| present, presenter view | presentera, presentatörsvy | |
| handout | åhörarkopior | |
| font | typsnitt | Font Book is *Typsnittsbok* |
| download | hämta | |
| default | standard | |
| Settings | Inställningar | |

## Turkish (tr)

A first draft, 2026-12-11, by machine (Claude). No Turkish speaker has
reviewed these terms or the translation yet; every word in
`beamer-builder_tr.ts` is unfinished until one does.

- macOS's words where macOS has them [measured, its `.loctable` files]:
  the menus *Dosya*, *Düzen*, *Görüntü* (View), *Pencere*, *Yardım*;
  *Son Kullanılanı Aç*, *Kaydet*, *Dışa Aktar…*, *Sil*, *Çoğalt*, *Geri
  Al*, *Yinele*, *Ayarlar…*, *İndir*, *Önizleme*, *Kenar Çubuğunu
  Göster/Gizle*, *Gerçek Boyut*, *Büyüt/Küçült*, *font*.
- Menu items and buttons in Title Case, as macOS writes Turkish (*Son
  Kullanılanı Aç*, *Çerçeveyi Sil…*), with Turkish casing (*İ*, *ı*);
  labels and sentences in sentence case.
- The user is *siz*, mostly implicit; instructions in the polite
  imperative (*Bir çerçeve seçin*).
- A picture is *resim*, since macOS's *Görüntü* is the View menu.
- A suffix after a name or placeholder takes an apostrophe, ’ as macOS
  writes it (*TeX’in*, *Çöp Sepeti’ne*). After `%1`, whose sound is not
  known, a sentence is turned so that none is needed (*%1 dosyası*).
- Quotation marks “…”; menu paths in them (*“Görüntü ▸ Çerçeve
  Satırlarını Kilitle”*).
- Menu bar: *&Dosya, Dü&zen, &Ekle, &Görüntü, G&it, &Sun, &Yardım*.
- One plural form, as Qt has for Turkish: a noun after a number stays
  singular (*%n slayt*).
- The percent sign comes before the number, written `%%1` (shown
  *%73*): Qt's `arg()` takes only a `%` followed by a digit.
- Discard is *Değişikliklerden Vazgeç*, as macOS writes it; *Vazgeç*
  alone is Cancel.

| English | Turkish | Note |
|---|---|---|
| deck | sunu | As macOS's *Slayt Sunusu* |
| frame | çerçeve | Beamer's frame; never *slayt* |
| slide | slayt | |
| overlay | katman | |
| block | blok | |
| column | sütun | |
| title page | başlık sayfası | |
| frame title | çerçeve başlığı | |
| title graphic | başlık resmi | |
| institute | kurum | |
| section, subsection, part | bölüm, alt bölüm, kısım | |
| table of contents | içindekiler | |
| navigation symbols | gezinme simgeleri | |
| speaker note, note | konuşmacı notu, not | |
| transition | geçiş | |
| alignment | hizalama | |
| label | etiket | |
| environment | ortam | |
| fragile (verbatim) | Kırılgan (verbatim) | |
| plain | sade | |
| squeeze | sıkıştır | |
| shrink to fit | sığacak şekilde küçült | |
| break over slides | birden çok slayta böl | |
| break equations | denklemleri böl | |
| shape: Standard (4:3), Wide (16:9) | en-boy oranı: Standart (4:3), Geniş (16:9) | |
| theme | tema | |
| colour theme, font theme, inner theme, outer theme | renk teması, font teması, iç tema, dış tema | Theme tab: *Renkler*, *Fontlar*, *İç*, *Dış* |
| look | görünüm | |
| template | şablon | |
| preset | hazır ayar | |
| My Themes, Beamer's Own, Popular Themes, Included With the App, Whole Decks | Temalarım, Beamer’ın Kendi Temaları, Popüler Temalar, Uygulamayla Gelenler, Hazır Sunular | |
| theme's own | temanın kendi değeri | Short form: *Temadan* |
| Bring In a Look | Görünüm Getir | Kept apart from Import… (*İçe Aktar…*) |
| headline, footline, sidebar | üst bilgi, alt bilgi, kenar çubuğu | |
| Format sidebar | Biçim kenar çubuğu | macOS's *Biçim* |
| Slide, Deck, Theme (tabs) | Slayt, Sunu, Tema | |
| source pane | kaynak bölmesi | |
| whole file | tüm dosya | |
| lock frame lines | çerçeve satırlarını kilitle | |
| Frames list, Files list | Çerçeveler, Dosyalar | |
| problems | sorunlar | |
| thumbnail | küçük resim | |
| preview | önizleme | |
| build, built (verb) | derlemek, derlendi | |
| a build (noun) | derleme | |
| typeset | dizmek | Kept apart from build |
| engine | motor | |
| root file | ana dosya | |
| preamble | önsöz bölümü (preamble) | |
| unsaved edits | kaydedilmemiş değişiklikler | |
| autosave | otomatik kaydetme | |
| reload from disk | diskten yeniden yükle | |
| keep mine | benimkileri koru | |
| package | paket | |
| data folder | veri klasörü | |
| programs this deck may run | bu sununun çalıştırabileceği programlar | |
| TeX's safe list | TeX’in güvenli listesi | |
| allow | izin ver | |
| present, presenter view | sun, sunucu görünümü | |
| handout | dağıtım notu | |
| font | font | macOS's word; Font Book is *Font İzlencesi* |
| download | indir | |
| default | varsayılan | |
| Settings | Ayarlar | |
