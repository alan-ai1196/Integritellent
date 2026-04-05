#include "cef-shell/win/main_window.h"

namespace aw {

SplitLayout ComputeSplitLayout(RECT client_rect, double left_ratio) {
  SplitLayout layout{};
  const int width = client_rect.right - client_rect.left;
  const int height = client_rect.bottom - client_rect.top;

  (void)left_ratio;
  const int safe_width = width > 0 ? width : 1;
  const int safe_height = height > 0 ? height : 1;

  layout.ui = {0, 0, safe_width, safe_height};
  layout.web = {0, 0, 1, 1};
  return layout;
}

}  // namespace aw
