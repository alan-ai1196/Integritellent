#include "app/win/main_window.h"

namespace aw {

SplitLayout ComputeSplitLayout(RECT client_rect, double left_ratio) {
  SplitLayout layout{};
  const int width = client_rect.right - client_rect.left;
  const int height = client_rect.bottom - client_rect.top;

  const int left_width = static_cast<int>(width * left_ratio);
  const int right_width = width - left_width;

  layout.ui = {0, 0, left_width, height};
  layout.web = {left_width, 0, left_width + right_width, height};
  return layout;
}

}  // namespace aw

