#include "UpNextActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>

#include "LibraryListActivity.h"
#include "MappedInputManager.h"
#include "ReadingListStore.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "util/NextReads.h"

namespace fui = freeink::ui;

UpNextActivity::UpNextActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("UpNext", renderer, mappedInput, /*wantsTouchLongPress=*/true) {}

void UpNextActivity::onEnter() {
  RenderLock lock(*this);
  UiListActivity::onEnter();
  READING_LIST.pruneMissing();
  refreshCurrentBook();
  pruneFinishedUpNext();
  rebuildRows();
}

int UpNextActivity::firstListRow() { return READING_LIST.getCurrent().path.empty() ? 0 : 1; }

int UpNextActivity::listCount() const {
  return firstListRow() + READING_LIST.getCount() + (READING_LIST.isFull() ? 0 : 1);
}

const char* UpNextActivity::headerTitle() const { return tr(STR_UP_NEXT); }

// Call with the render lock held: the render task reads the rows.
void UpNextActivity::rebuildRows() {
  labels.clear();
  authors.clear();
  items.clear();
  const auto& books = READING_LIST.getBooks();
  const int first = firstListRow();
  labels.reserve(first + books.size());
  authors.reserve(first + books.size());
  if (first > 0) {
    labels.push_back(READING_LIST.getCurrent().title);
    authors.push_back(READING_LIST.getCurrent().author);
  }
  for (size_t i = 0; i < books.size(); ++i) {
    labels.push_back(std::to_string(i + 1) + ". " + books[i].title);
    authors.push_back(books[i].author);
  }
  for (int i = 0; i < listCount(); ++i) {
    fui::ListItem item;
    const bool isBook = i < static_cast<int>(labels.size());
    item.label = isBook ? labels[i].c_str() : tr(STR_UP_NEXT_ADD);
    if (isBook && !authors[i].empty()) item.subtitle = authors[i].c_str();
    item.icon = listIconFor(isBook ? UIIcon::Book : UIIcon::Library, 32);
    if (first > 0 && i == 0) item.sectionHeading = tr(STR_CURRENTLY_READING);
    if (first > 0 && i == first) item.sectionHeading = tr(STR_UP_NEXT);
    item.actionValue = static_cast<int16_t>(i);
    items.push_back(item);
  }
  nav.selected = std::clamp<int>(nav.selected, 0, listCount() - 1);
  nav.followOnBuild = true;
}

void UpNextActivity::activateIndex(const int index) {
  if (optionPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  const int place = index - firstListRow();
  if (place < 0) {
    onSelectBook(std::string(READING_LIST.getCurrent().path));
  } else if (place < READING_LIST.getCount()) {
    showBookOptions(place);
  } else {
    addBook();
  }
}

void UpNextActivity::addBook() {
  auto library = makeUniqueNoThrow<LibraryListActivity>(renderer, mappedInput, LibraryListActivity::Mode::AddToUpNext);
  if (!library) {
    LOG_ERR("NEXT", "OOM: library");
    return;
  }
  startActivityForResult(std::move(library), [this](const ActivityResult&) {
    {
      RenderLock lock(*this);
      rebuildRows();
    }
    requestUpdate();
  });
}

void UpNextActivity::showBookOptions(const int index) {
  const auto& book = READING_LIST.getBooks()[index];
  const int last = READING_LIST.getCount() - 1;
  enum class Choice : uint8_t { Open, Current, Top, Up, Down, Remove };
  std::vector<Choice> choices{Choice::Open};
  std::vector<const char*> options{tr(STR_OPEN)};
  const auto offer = [&](const bool available, const Choice choice, const char* label) {
    if (!available) return;
    choices.push_back(choice);
    options.push_back(label);
  };
  offer(true, Choice::Current, tr(STR_MAKE_CURRENT));
  offer(index > 1, Choice::Top, tr(STR_MOVE_TO_TOP));
  offer(index > 0, Choice::Up, tr(STR_MOVE_UP));
  offer(index < last, Choice::Down, tr(STR_MOVE_DOWN));
  offer(true, Choice::Remove, tr(STR_UP_NEXT_REMOVE));
  optionPopup.show(tr(STR_UP_NEXT), book.title.c_str(), options.data(), static_cast<int>(options.size()), 0,
                   [this, index, book, choices](const int picked) {
                     if (choices[picked] == Choice::Open) {
                       app.clearTapFlash();
                       onSelectBook(book.path);
                       return;
                     }
                     RenderLock lock(*this);
                     int target = index;
                     if (choices[picked] == Choice::Remove) {
                       READING_LIST.removeByPath(book.path);
                     } else if (choices[picked] == Choice::Current) {
                       setCurrentBook(book.path, book.title, book.author);
                       target = -firstListRow();
                     } else {
                       target = choices[picked] == Choice::Top ? 0 : index + (choices[picked] == Choice::Up ? -1 : 1);
                       READING_LIST.move(index, target);
                     }
                     nav.selected = firstListRow() + target;
                     rebuildRows();
                   });
  requestUpdate();
}

bool UpNextActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

void UpNextActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  fui::ListProps props = makeListProps();
  props.count = static_cast<uint16_t>(items.size());
  props.items = items.data();
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  syncListViewport(screen, props);
  screen.list(props);
}

void UpNextActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}
