#pragma once

#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

// The reading list: pick books from the library, put them in order, open one.
class UpNextActivity final : public UiListActivity {
 public:
  UpNextActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void render(RenderLock&& lock) override;

 private:
  // The list, then "Add a book" while there is room.
  int listCount() const override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override { activateIndex(index); }
  bool handleCustomInput() override;
  const char* headerTitle() const override;

  void showBookOptions(int index);
  void addBook();
  void rebuildRows();

  // Storage for the rows the render task draws.
  std::vector<std::string> labels;
  std::vector<std::string> authors;
  std::vector<freeink::ui::ListItem> items;
  OptionPopup optionPopup;
};
