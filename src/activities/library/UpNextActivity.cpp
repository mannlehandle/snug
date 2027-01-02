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
  pruneFinishedUpNext();
  rebuildRows();
}

int UpNextActivity::listCount() const { return READING_LIST.getCount() + (READING_LIST.isFull() ? 0 : 1); }

const char* UpNextActivity::headerTitle() const { return tr(STR_UP_NEXT); }

// Call with the render lock held: the render task reads the rows.
void UpNextActivity::rebuildRows() {
  labels.clear();
  authors.clear();
  items.clear();
  const auto& books = READING_LIST.getBooks();
  labels.reserve(books.size());
  authors.reserve(books.size());
  for (size_t i = 0; i < books.size(); ++i) {
    labels.push_back(std::to_string(i + 1) + ". " + books[i].title);
    authors.push_back(books[i].author);
  }
  for (int i = 0; i < listCount(); ++i) {
    fui::ListItem item;
    const bool isBook = i < static_cast<int>(books.size());
    item.label = isBook ? labels[i].c_str() : tr(STR_UP_NEXT_ADD);
    if (isBook && !authors[i].empty()) item.subtitle = authors[i].c_str();
    item.icon = listIconFor(isBook ? UIIcon::Book : UIIcon::Library, 32);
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
  if (index < READING_LIST.getCount()) {
    showBookOptions(index);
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
  enum class Choice : uint8_t { Open, Top, Up, Down, Remove };
  std::vector<Choice> choices{Choice::Open};
  std::vector<const char*> options{tr(STR_OPEN)};
  const auto offer = [&](const bool available, const Choice choice, const char* label) {
    if (!available) return;
    choices.push_back(choice);
    options.push_back(label);
  };
  offer(index > 1, Choice::Top, tr(STR_MOVE_TO_TOP));
  offer(index > 0, Choice::Up, tr(STR_MOVE_UP));
  offer(index < last, Choice::Down, tr(STR_MOVE_DOWN));
  offer(true, Choice::Remove, tr(STR_UP_NEXT_REMOVE));
  optionPopup.show(tr(STR_UP_NEXT), book.title.c_str(), options.data(), static_cast<int>(options.size()), 0,
                   [this, index, path = book.path, choices](const int picked) {
                     if (choices[picked] == Choice::Open) {
                       app.clearTapFlash();
                       onSelectBook(path);
                       return;
                     }
                     RenderLock lock(*this);
                     int target = index;
                     if (choices[picked] == Choice::Remove) {
                       READING_LIST.removeByPath(path);
                     } else {
                       target = choices[picked] == Choice::Top ? 0 : index + (choices[picked] == Choice::Up ? -1 : 1);
                       READING_LIST.move(index, target);
                     }
                     nav.selected = target;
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
