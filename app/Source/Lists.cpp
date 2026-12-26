#include "Lists.h"
#include "Look.h"
#include "Theme.h"

using namespace juce;

static Font big(){ return eui::theme().ui(15, 600); }
static Font small(){ return eui::theme().ui(12, 500); }
static int wide(const Font& f, const String& s){ return (int)std::ceil(GlyphArrangement::getStringWidth(f, s)); }
int List::need(const Line& l) const { return jmax(64, in_ + jmax(wide(l.heading ? small() : big(), l.text), l.small.isEmpty() ? 0 : wide(small(), l.small)) + (l.ticked || l.inside ? MARK : 0) + in_); }

// ----- one at a time -----
static Component::SafePointer<List> open_;
std::function<Point<float>(const MouseInputSource&)> List::fingerAt = [](const MouseInputSource& s){ return s.getScreenPosition(); };
List* List::top(){ return open_ != nullptr && open_->isCurrentlyModal(false) ? open_.getComponent() : nullptr; }
bool List::closeAll(){ if (auto* l = top()){ l->close(); return true; } return false; }
void List::touchesLost(){ if (auto* l = top()){ l->lost_ = true; l->held_.reset(); l->light(-1); l->backLit_ = false; l->repaint(); } }
void List::show(const PopupMenu& what, Component* at, std::function<void(int)> then, Rectangle<int> part){
  if (!at || what.getNumItems() == 0) return;
  closeAll();
  auto* over = at->getTopLevelComponent(); if (auto* w = dynamic_cast<ResizableWindow*>(over)) if (auto* c = w->getContentComponent()) over = c;
  auto* l = new List(what, *over, *at, part); open_ = l;
  over->addAndMakeVisible(l); l->toFront(false);
  l->enterModalState(false, ModalCallbackFunction::create([then](int r){ if (r != 0 && then) then(r); }), true);
}
void List::say(const String& line, Component* at){ PopupMenu m; m.addItem(-1, line, false); show(m, at); }

List::List(const PopupMenu& what, Component& over, Component& at, Rectangle<int> part){
  setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false); setAlwaysOnTop(true);
  addAndMakeVisible(page_); page_.setViewedComponent(&body_, false); page_.setScrollBarsShown(true, false); page_.setScrollBarThickness(3); page_.setScrollOnDragMode(Viewport::ScrollOnDragMode::all);
  room_ = over.getLocalBounds();   // without what the system keeps for its bars and its own gestures
  if (const auto* d = Desktop::getInstance().getDisplays().getDisplayForRect(over.getScreenBounds())){
    const auto free = over.getLocalArea(nullptr, d->userArea.getIntersection(d->safeAreaInsets.subtractedFrom(d->totalArea))).getIntersection(room_); if (free.getHeight() >= 3 * ROW) room_ = free; }
  at_ = over.getLocalArea(&at, part.isEmpty() ? at.getLocalBounds() : part); wide_ = jmin(400, part.getWidth() - 2 * PAD);
  for (auto& s : Desktop::getInstance().getMouseSources()) if (s.isDragging()){ held_ = s; heldAt_ = fingerAt(s); startTimerHz(60); break; }
  levels_.push_back({ what, {}, 0 }); open();
}
List::~List(){ page_.setViewedComponent(nullptr, false); }

void List::close(int id){
  stopTimer(); held_.reset(); if (isCurrentlyModal(false)) exitModalState(id); setVisible(false);
}
void List::visibilityChanged(){ if (!isVisible() && isCurrentlyModal(false)) exitModalState(0); }   // (hidden with everything else, as the window is laid out again)
bool List::back(){
  if (levels_.size() < 2){ close(); return true; }
  levels_.pop_back(); open(); page_.setViewPosition(0, levels_.back().slid); return true;
}

// ----- what's on it, and where -----
void List::open(){
  lit_ = -1; backLit_ = false; lines_.clear(); title_ = {}; backs_ = levels_.size() > 1; if (foot_ != nullptr) removeChildComponent(foot_.get()); foot_ = nullptr;
  if (backs_) title_ = levels_.back().name;
  std::vector<int> ends; bool rule = false;          // where its groups end
  for (PopupMenu::MenuItemIterator it(levels_.back().menu); it.next();){
    auto& i = it.getItem();
    if (i.customComponent != nullptr){ foot_ = i.customComponent; continue; }
    if (i.isSeparator) rule = true;
    else if (i.isSectionHeader && lines_.empty() && title_.isEmpty()) title_ = i.text;
    else { Line l; l.text = i.text; l.small = i.shortcutKeyDescription; l.id = i.itemID; l.on = i.isEnabled; l.ticked = i.isTicked; l.heading = i.isSectionHeader; l.rule = rule; l.action = i.action;
      if (i.subMenu != nullptr) l.inside = std::make_shared<PopupMenu>(*i.subMenu);
      lines_.push_back(std::move(l)); rule = false; }
    if (i.shouldBreakAfter && !lines_.empty()) ends.push_back((int)lines_.size());
  }
  const int n = (int)lines_.size(); if (ends.empty() || ends.back() != n) ends.push_back(n);
  const int w = room_.getWidth() - 2 * EDGE - 2 * PAD, h = room_.getHeight() - 2 * EDGE - 2 * PAD - (title_.isEmpty() ? 0 : ROW) - (foot_ != nullptr ? ROW : 0), groups = (int)ends.size();
  // so many columns: its groups, one each, or read down one and on in the next
  auto split = [&](int c){ if (c == groups) return ends; std::vector<int> e; const int rows = (n + c - 1) / c; for (int k = 1; k <= c; k++) e.push_back(jmin(n, k * rows)); return e; };
  auto widths = [&](const std::vector<int>& e){ std::vector<int> o; int k = 0; for (int end : e){ int m = 0; for (; k < end; k++) m = jmax(m, need(lines_[(size_t)k])); o.push_back(m); } return o; };
  auto rowsOf = [&](const std::vector<int>& e){ int m = 0, k = 0; for (int end : e){ m = jmax(m, end - k); k = end; } return m; };
  auto sum = [](const std::vector<int>& o){ int s = 0; for (int q : o) s += q; return s; };
  in_ = IN; std::vector<int> cut = split(1), wd = widths(cut); bool fits = false;
  for (int in : { IN, IN / 2 }){                      // (a little closer to its sides, where that's what it takes: 320 wide)
    if (fits) break; in_ = in;
    for (int c = groups > 1 ? groups : n > 8 ? 2 : 1; c <= jmin(n, 7) && !fits; c++){   // (a long one in two at least: a thumb has less far to go)
      const auto e = split(c), o = widths(e); if (sum(o) > w) break;
      cut = e; wd = o; fits = rowsOf(e) * ROW <= h; }
  }
  if (!fits && sum(widths(split(1))) <= w && cut.size() == 1){ in_ = IN; wd = widths(cut); }
  columns_ = (int)cut.size();
  int least = jmin(w, jmax(backs_ ? 200 : 120, wide_, columns_ > 1 ? columns_ * 120 : 0));   // (a thumb wide, where there's room) if (title_.isNotEmpty()) least = jmax(least, jmin(w, IN + wide(eui::theme().ui(15, 800), title_) + (backs_ ? MARK : 0) + IN));
  if (foot_ != nullptr){ int fw = 0, fh = 0; foot_->getIdealSize(fw, fh); least = jmax(least, jmin(w, fw)); }
  const int over = jmax(0, least - sum(wd)); for (int& q : wd) q += over / columns_; wd.back() += over % columns_;
  if (columns_ == 1) wd[0] = jmin(w, wd[0]);
  const int inside = sum(wd), rows = rowsOf(cut), high = jmin(h, rows * ROW);
  edges_.clear(); { int x = 0, k = 0; for (size_t c = 0; c < cut.size(); c++){ edges_.push_back(x); for (int y = 0; k < cut[c]; k++, y += ROW) lines_[(size_t)k].r = { x, y, wd[c], ROW }; x += wd[c]; } }
  for (auto& l : lines_) if (l.r.getY() == 0) l.rule = false;
  // under the key it came from, else over it, else where it fits; its nearer edge along the key's
  const int W = inside + 2 * PAD, H = high + 2 * PAD + (title_.isEmpty() ? 0 : ROW) + (foot_ != nullptr ? ROW : 0); const auto safe = room_.reduced(EDGE);
  int x = at_.getCentreX() > room_.getCentreX() ? at_.getRight() - W : at_.getX(), y = at_.getBottom() + 4;
  if (y + H > safe.getBottom() && at_.getY() - 4 - H >= safe.getY()) y = at_.getY() - 4 - H;
  if (backs_ && getWidth() > 0){ x = getX(); y = getY(); }   // (a list in a list: where that one was, so the way back is always in the same place)
  setBounds(jlimit(safe.getX(), jmax(safe.getX(), safe.getRight() - W), x), jlimit(safe.getY(), jmax(safe.getY(), safe.getBottom() - H), y), W, H);
  auto r = getLocalBounds().reduced(PAD); head_ = title_.isEmpty() ? Rectangle<int>() : r.removeFromTop(ROW);
  if (foot_ != nullptr){ addAndMakeVisible(foot_.get()); foot_->setBounds(r.removeFromBottom(ROW)); }
  body_.setSize(inside, rows * ROW); page_.setBounds(r); page_.setViewPosition(0, 0);
  if (slides()) for (auto& l : lines_) if (l.ticked && l.r.getBottom() > high){ page_.setViewPosition(0, l.r.getCentreY() - high / 2); break; }   // the one that's on: in sight
  repaint(); body_.repaint();
}
Rectangle<int> List::lineArea(int k) const { return isPositiveAndBelow(k, (int)lines_.size()) ? lines_[(size_t)k].r.translated(page_.getX() - page_.getViewPositionX(), page_.getY() - page_.getViewPositionY()) : Rectangle<int>(); }
bool List::whole(int k) const { const auto& l = lines_[(size_t)k]; return need(l) <= l.r.getWidth() || (!l.heading && l.small.isEmpty() && lines_.size() == 1); }
int List::lineAt(Point<int> p) const { for (int k = 0; k < (int)lines_.size(); k++) if (lines_[(size_t)k].r.contains(p)) return k; return -1; }

// ----- touches -----
void List::light(int k){ if (k >= 0 && (!lines_[(size_t)k].on || lines_[(size_t)k].heading)) k = -1; if (k == lit_) return; lit_ = k; body_.repaint(); }
void List::pick(int k){
  if (!isPositiveAndBelow(k, (int)lines_.size())) return; const Line l = lines_[(size_t)k];
  if (lines_.size() == 1 && !l.on){ close(); return; }   // (a message)
  if (!l.on || l.heading) return;
  if (l.inside){ levels_.back().slid = page_.getViewPositionY(); levels_.push_back({ *l.inside, l.text, 0 }); open(); return; }
  close(l.id); if (l.action) MessageManager::callAsync(l.action);
}
void List::Lines::mouseDown(const MouseEvent& e){ l.lost_ = false; l.pageAt_ = l.page_.getViewPosition(); l.light(l.lineAt(e.getPosition())); }
void List::Lines::mouseDrag(const MouseEvent& e){
  if (l.lost_) return; if (l.page_.getViewPosition() != l.pageAt_){ l.light(-1); return; }   // it slides: no line
  l.light(l.slides() && e.getDistanceFromDragStart() > 8 ? -1 : l.lineAt(e.getPosition()));
}
void List::Lines::mouseUp(const MouseEvent& e){
  const int k = l.lineAt(e.getPosition()); const bool slid = l.lost_ || l.page_.getViewPosition() != l.pageAt_, message = l.lines_.size() == 1 && !l.lines_[0].on; const bool was = k >= 0 && k == l.lit_; l.light(-1);
  if (!slid && (was || (message && k == 0))) l.pick(k);
}
void List::mouseDown(const MouseEvent& e){ lost_ = false; backLit_ = backs_ && head_.contains(e.getPosition()); if (backLit_) repaint(head_); }
void List::mouseUp(const MouseEvent& e){ const bool b = backLit_; backLit_ = false; repaint(head_); if (b && head_.contains(e.getPosition())) back(); }
void List::timerCallback(){   // the finger that opened it hasn't lifted yet: JUCE sends it nowhere now, so it's looked for
  if (!held_ || !held_->isDragging()){ stopTimer(); held_.reset(); const int k = lit_; light(-1); if (heldMoved_ && k >= 0) pick(k); return; }
  const auto p = fingerAt(*held_); if (p.getDistanceFrom(heldAt_) > 12) heldMoved_ = true;
  if (heldMoved_){ const auto q = page_.getLocalPoint(nullptr, p).roundToInt(); light(page_.getLocalBounds().contains(q) ? lineAt(q + page_.getViewPosition()) : -1); }
}

// ----- the look -----
void List::paint(Graphics& g){
  const auto r = getLocalBounds().toFloat(); g.setColour(eui::theme().sRaised); g.fillRoundedRectangle(r, 10); g.setColour(eui::theme().keyHi.brighter(0.25f)); g.drawRoundedRectangle(r.reduced(0.5f), 9.5f, 1);
  if (!head_.isEmpty()){
    auto h = head_.toFloat(); if (backLit_){ g.setColour(eui::theme().keyHi); g.fillRoundedRectangle(h, 6); }
    g.setColour(eui::theme().sText); auto t = h.reduced((float)IN, 0);
    if (backs_){ const auto a = t.removeFromLeft((float)MARK); Path p; const float x = a.getX() + 3, y = a.getCentreY(); p.startNewSubPath(x + 6, y - 6); p.lineTo(x, y); p.lineTo(x + 6, y + 6); g.strokePath(p, PathStrokeType(2, PathStrokeType::curved, PathStrokeType::rounded)); }
    g.setFont(eui::theme().ui(15, 800)); g.drawText(title_, t, Justification::centredLeft, true);
    g.setColour(eui::theme().keyLine); g.fillRect(h.getX(), h.getBottom() - 1, h.getWidth(), 1.f);
  }
  if (foot_ != nullptr){ g.setColour(eui::theme().keyLine); g.fillRect((float)foot_->getX(), (float)foot_->getY(), (float)foot_->getWidth(), 1.f); }
}
void List::Lines::paint(Graphics& g){
  const auto& t = eui::theme(); g.fillAll(t.sRaised);
  for (size_t c = 1; c < l.edges_.size(); c++){ g.setColour(t.sLine); g.fillRect(l.edges_[c], 6, 1, getHeight() - 12); }
  const bool message = l.lines_.size() == 1;
  for (int k = 0; k < (int)l.lines_.size(); k++){
    const auto& n = l.lines_[(size_t)k]; if (!g.clipRegionIntersects(n.r)) continue; auto r = n.r.toFloat();
    if (n.rule){ g.setColour(t.keyLine); g.fillRect(r.getX() + 6, r.getY(), r.getWidth() - 12, 1.f); }
    if (k == l.lit_ || n.ticked){ g.setColour(k == l.lit_ ? t.keyHi : Colour(0xff22242A)); g.fillRoundedRectangle(r.reduced(2), 6); }
    const Colour ink = n.heading ? t.sQuiet : t.sText.withMultipliedAlpha(n.on || message ? 1.f : 0.45f); auto w = r.reduced((float)l.in_, 0); g.setColour(ink);
    if (n.ticked){ const auto a = w.removeFromRight((float)MARK - 4); Path p; const float x = a.getRight() - 12, y = a.getCentreY(); p.startNewSubPath(x, y); p.lineTo(x + 4, y + 4); p.lineTo(x + 12, y - 5); g.strokePath(p, PathStrokeType(2, PathStrokeType::curved, PathStrokeType::rounded)); }
    else if (n.inside){ const auto a = w.removeFromRight((float)MARK - 4); Path p; const float x = a.getRight() - 6, y = a.getCentreY(); p.startNewSubPath(x, y - 5); p.lineTo(x + 5, y); p.lineTo(x, y + 5); g.setColour(t.sQuiet); g.strokePath(p, PathStrokeType(2, PathStrokeType::curved, PathStrokeType::rounded)); g.setColour(ink); }
    if (n.small.isNotEmpty()){ g.setFont(big()); g.drawText(n.text, w.withHeight(19).translated(0, 5), Justification::centredLeft, true); g.setColour(t.sQuiet); g.setFont(small()); g.drawText(n.small, w.withTop(w.getY() + 24).withHeight(15), Justification::centredLeft, true); }
    else { g.setFont(n.heading ? small() : big()); if (message) g.drawFittedText(n.text, w.toNearestInt(), Justification::centredLeft, 2, 0.9f); else g.drawText(n.text, w, Justification::centredLeft, true); }
  }
}
