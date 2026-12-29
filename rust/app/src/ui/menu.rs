//! Menus déroulants, avec sous-menus, dessinés par-dessus la fenêtre.

use std::rc::Rc;

use gpui::{
    AnyElement, Context, InteractiveElement, IntoElement, MouseButton, ParentElement, ScrollHandle, SharedString,
    StatefulInteractiveElement, Styled, Window, canvas, div, px, rgb,
};

use super::layout::{HEIGHT, WIDTH};
use super::painter::{Align, Painter, Rect, alpha, colour, rect};
use super::{Action, Editor};

#[derive(Clone)]
enum Kind {
    Action(Action),
    Submenu(Vec<MenuItem>),
    Header,
    Separator,
}

#[derive(Clone)]
pub struct MenuItem {
    text: SharedString,
    ticked: bool,
    enabled: bool,
    colour: u32,
    kind: Kind,
}

impl MenuItem {
    fn new(text: impl Into<SharedString>, kind: Kind) -> Self {
        Self { text: text.into(), ticked: false, enabled: true, colour: colour::TEXT, kind }
    }
    pub fn action(
        text: impl Into<SharedString>,
        action: impl Fn(&mut Editor, &mut Window, &mut Context<Editor>) + 'static,
    ) -> Self {
        Self::new(text, Kind::Action(Rc::new(action)))
    }
    pub fn submenu(text: impl Into<SharedString>, items: Vec<MenuItem>) -> Self {
        Self::new(text, Kind::Submenu(items))
    }
    pub fn header(text: impl Into<SharedString>) -> Self {
        Self::new(text, Kind::Header)
    }
    pub fn separator() -> Self {
        Self::new("", Kind::Separator)
    }
    pub fn ticked(mut self, ticked: bool) -> Self {
        self.ticked = ticked;
        self
    }
    pub fn enabled(mut self, enabled: bool) -> Self {
        self.enabled = enabled;
        self
    }
    pub fn coloured(mut self, colour: u32) -> Self {
        self.colour = colour;
        self
    }
    fn height(&self) -> f32 {
        if matches!(self.kind, Kind::Separator) { 9.0 } else { ROW }
    }
    fn is_selectable(&self) -> bool {
        self.enabled && matches!(self.kind, Kind::Action(_) | Kind::Submenu(_))
    }
}

struct Column {
    items: Vec<MenuItem>,
    area: Rect,
    scroll: ScrollHandle,
    /// Sous-menu ouvert dans la colonne suivante.
    open: Option<usize>,
}

/// Menu ouvert : une colonne par niveau de sous-menu.
pub struct Menu {
    accent: u32,
    columns: Vec<Column>,
}

const ROW: f32 = 22.0;
const BORDER: f32 = 4.0;
const MARGIN: f32 = 6.0;
/// Place de la coche à gauche et de la flèche de sous-menu à droite.
const SIDES: (f32, f32) = (24.0, 24.0);

impl Editor {
    /// Ouvre un menu sous `anchor`, au moins aussi large que lui.
    pub fn open_menu(&mut self, anchor: Rect, accent: u32, items: Vec<MenuItem>, window: &mut Window) {
        let (width, height) = measure(&items, window);
        let width = width.max(anchor.w);
        let below = HEIGHT - MARGIN - anchor.bottom();
        let above = anchor.y - MARGIN;
        // En dessous si le menu y tient, sinon du côté où il reste le plus de place.
        let (y, height) = if height <= below || below >= above {
            (anchor.bottom(), height.min(below))
        } else {
            (anchor.y - height.min(above), height.min(above))
        };
        let x = anchor.x.min(WIDTH - MARGIN - width).max(MARGIN);
        self.menu = Some(Menu { accent, columns: vec![Column::new(items, rect(x, y, width, height))] });
    }

    fn open_submenu(&mut self, level: usize, index: usize, window: &mut Window) {
        let Some(menu) = &mut self.menu else { return };
        let Some(column) = menu.columns.get_mut(level) else { return };
        if column.open == Some(index) {
            return;
        }
        let area = column.area;
        let scrolled: f32 = column.scroll.offset().y.into();
        let top = area.y + BORDER + scrolled + column.items[..index].iter().map(MenuItem::height).sum::<f32>();
        let submenu = match &column.items[index].kind {
            Kind::Submenu(items) if column.items[index].enabled => Some(items.clone()),
            _ => None,
        };
        column.open = submenu.is_some().then_some(index);
        menu.columns.truncate(level + 1);
        if let Some(items) = submenu {
            let (width, height) = measure(&items, window);
            let height = height.min(HEIGHT - 2.0 * MARGIN);
            let x = if area.right() + width <= WIDTH - MARGIN { area.right() } else { area.x - width };
            let y = (top - BORDER).min(HEIGHT - MARGIN - height).max(MARGIN);
            menu.columns.push(Column::new(items, rect(x.max(MARGIN), y, width, height)));
        }
    }

    pub fn render_menu(&self, cx: &mut Context<Self>) -> Option<AnyElement> {
        let menu = self.menu.as_ref()?;
        let close = cx.listener(|this, _: &gpui::MouseDownEvent, _, cx| {
            this.menu = None;
            this.edited(cx);
        });
        let columns = menu.columns.iter().enumerate().map(|(level, column)| {
            let r = column.area;
            let rows = column.items.iter().enumerate().map(|(index, item)| {
                let shown = item.clone();
                let (accent, open) = (menu.accent, column.open == Some(index));
                let row = div()
                    .id(("item", index))
                    .w_full()
                    .h(px(item.height()))
                    .flex_none()
                    .child(
                        canvas(
                            |_, _, _| (),
                            move |bounds, (), window, cx| {
                                paint_row(&mut Painter::new(bounds, true, window, cx), &shown, accent, open)
                            },
                        )
                        .size_full(),
                    )
                    .on_hover(cx.listener(move |this, hovered: &bool, window, cx| {
                        if *hovered {
                            this.open_submenu(level, index, window);
                            cx.notify();
                        }
                    }));
                let Kind::Action(action) = &item.kind else { return row };
                if !item.enabled {
                    return row;
                }
                let action = action.clone();
                row.on_mouse_up(
                    MouseButton::Left,
                    cx.listener(move |this, _, window, cx| {
                        this.menu = None;
                        action(this, window, cx);
                        this.edited(cx);
                    }),
                )
            });
            div()
                .id(("column", level))
                .absolute()
                .left(px(r.x))
                .top(px(r.y))
                .w(px(r.w))
                .h(px(r.h))
                .p(px(BORDER - 1.0))
                .bg(rgb(colour::FIELD))
                .border_1()
                .border_color(alpha(menu.accent, 0.55))
                .rounded(px(4.0))
                .occlude()
                .flex()
                .flex_col()
                .overflow_y_scroll()
                .track_scroll(&column.scroll)
                .on_mouse_down(MouseButton::Left, |_, _, cx| cx.stop_propagation())
                .children(rows)
        });
        Some(
            div()
                .id("menu")
                .absolute()
                .size_full()
                .occlude()
                .on_mouse_down(MouseButton::Left, close)
                .children(columns)
                .into_any_element(),
        )
    }
}

impl Column {
    fn new(items: Vec<MenuItem>, area: Rect) -> Self {
        let scroll = ScrollHandle::new();
        if let Some(ticked) = items.iter().position(|item| item.ticked) {
            scroll.scroll_to_item(ticked);
        }
        Self { items, area, scroll, open: None }
    }
}

fn measure(items: &[MenuItem], window: &mut Window) -> (f32, f32) {
    let widest = items.iter().map(|item| Painter::measure(&item.text, 15.0, true, window)).fold(0.0, f32::max);
    let height: f32 = items.iter().map(MenuItem::height).sum();
    (widest + SIDES.0 + SIDES.1 + 2.0 * BORDER, height + 2.0 * BORDER)
}

fn paint_row(p: &mut Painter, item: &MenuItem, accent: u32, open: bool) {
    let area = p.area();
    if matches!(item.kind, Kind::Separator) {
        p.horizontal(area.h / 2.0, 6.0, area.w - 6.0, colour::EDGE);
        return;
    }
    if item.is_selectable() && (open || p.hovers(area)) {
        p.round(area, 3.0, alpha(accent, 0.28));
    }
    let mut text = area.inset(SIDES.0, 0.0);
    let (tint, bold) = match item.kind {
        Kind::Header => {
            text = area.inset(8.0, 0.0);
            (alpha(accent, 1.0), true)
        }
        _ => (alpha(item.colour, if item.enabled { 1.0 } else { 0.4 }), false),
    };
    p.text(&item.text, text, 15.0, bold, Align::Left, tint);
    let middle = area.h / 2.0;
    if item.ticked {
        p.polyline(&[(8.0, middle), (11.0, middle + 4.0), (17.0, middle - 4.0)], 2.0, accent);
    }
    if matches!(item.kind, Kind::Submenu(_)) {
        let x = area.w - 13.0;
        p.polygon(&[(x, middle - 4.0), (x + 5.0, middle), (x, middle + 4.0)], tint);
    }
}
