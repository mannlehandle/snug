#pragma once

#include <array>
#include <atomic>
#include <string>

#include "ClippingStore.h"
#include "activities/UiTabListActivity.h"
#include "clippings/ClippingPreview.h"
#include "components/OptionPopup.h"
#include "journal/HighlightIndex.h"
#include "journal/ReadingDiary.h"

// The reader's own pages: every highlight from every book, and what was read on which day.
class JournalActivity final : public UiTabListActivity {
 public:
  JournalActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void render(RenderLock&& lock) override;

 private:
  static constexpr int HIGHLIGHTS = 0;
  static constexpr int DIARY = 1;
  static constexpr int TABS = 2;
  // More rows than any page shows, with one to spare for the row cut off at the bottom.
  static constexpr int ROW_WINDOW = 16;

  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override { activateIndex(index); }
  int tabCount() const override { return TABS; }
  int activeTab() const override { return tab; }
  const char* tabLabel(int index) const override;
  void onTabAction(int index) override;
  void stepTab(int direction) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  void onBackButton() override;
  const char* headerTitle() const override;
  void drawFooter() override;
  void present() override;

  void selectTab(int index);
  // Reads the whole log, so only when the diary is first opened.
  void loadDiary();
  void buildHighlights(UiScreen& screen);
  void buildDiary(UiScreen& screen);
  void readHighlightRows(int first);
  void listRows(UiScreen& screen, freeink::ui::ListProps& props);
  void readHighlight(int index);
  // Empty when the book is no longer on the card.
  std::string findBook(int index) const;
  void openBook(int index);
  void confirmDelete(int index);

  int tab = HIGHLIGHTS;
  HighlightIndex highlights;
  ReadingDiary diary;
  bool diaryLoaded = false;
  // True until the release of a press that began on another screen.
  bool ignoreConfirmRelease = false;
  OptionPopup optionPopup;
  std::atomic<bool> behindPopup{false};

  // The rows on screen; the render task draws from these.
  int windowFirst = -1;
  int windowCount = 0;
  std::array<std::array<char, clippingPreview::BUFFER_BYTES>, ROW_WINDOW> quotes{};
  std::array<std::string, ROW_WINDOW> details;
  std::array<std::string, ROW_WINDOW> headings;
  std::array<freeink::ui::ListItem, ROW_WINDOW> items{};
};
