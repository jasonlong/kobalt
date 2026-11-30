#include "readwise_book_picker.h"
#include "support/strings.h"
#include "ui/dialogs/choice_sheet.h"
#include "ui/controls/options.h"
#include "ui/controls/buttons.h"
#include "ui/controls/query_edit.h"
#include "ui/style/fonts.h"
#include "ui/style/styles.h"
#include <QVBoxLayout>
#include <QTimer>
#include <QHBoxLayout>
#include <QDynamicPropertyChangeEvent>
#include <algorithm>

namespace kobalt::reader {
ReadwiseBookPicker::ReadwiseBookPicker(QWidget *host, KeyboardFactory keyboard)
    : QObject(nullptr), host_(host), makeKeyboard_(std::move(keyboard))
{
    host_->window()->installEventFilter(this);
}

ReadwiseBookPicker::~ReadwiseBookPicker()
{
    dismiss();
}

void ReadwiseBookPicker::open(QVector<readwise::Book> books, const QString &current,
                              const QString &query, bool download)
{
    dismiss();
    books_ = std::move(books);
    std::sort(books_.begin(), books_.end(), [](const readwise::Book &a, const readwise::Book &b) {
        return QString::localeAwareCompare(a.title, b.title) < 0;
    });
    current_ = current;
    query_ = query;
    download_ = download;
    showChoices();
}

void ReadwiseBookPicker::closeChoices()
{
    if (!choices_)
        return;
    choices_->hide();
    choices_->deleteLater();
    choices_.clear();
}

void ReadwiseBookPicker::closeSearch()
{
    searchSubmitting_ = false;
    if (keyboard_) {
        keyboard_->hide();
        keyboard_->submitted = { };
        keyboard_.reset();
    }
    if (search_) {
        search_->hide();
        search_->deleteLater();
        search_.clear();
    }
}

void ReadwiseBookPicker::dismiss()
{
    closeSearch();
    closeChoices();
}

void ReadwiseBookPicker::showChoices()
{
    closeChoices();
    QVector<readwise::Book> filtered;
    const auto query = readwise::normalized(query_);
    for (const auto &book : books_)
        if (query.isEmpty() || readwise::normalized(book.title + ' ' + book.author).contains(query))
            filtered.append(book);
    const auto hint = filtered.isEmpty()
            ? strings::get("readwise.no_search_results")
            : strings::get(download_ ? "readwise.library_hint" : "readwise.choose_hint");
    const auto sheet = ui::makeChoiceSheet(
            host_, "readwiseBooks",
            strings::get(download_ ? "readwise.library" : "readwise.choose"), hint);
    choices_ = sheet.overlay;
    const auto cancel = [this] { dismiss(); };
    choices_->dismissed = cancel;
    auto *searchButton =
            ui::makeCaptionButton(sheet.overlay->card(), nullptr, "readwiseSearch",
                                  strings::get("readwise.search"), [this] { search(); });
    searchButton->setCaption(query_.isEmpty() ? strings::get("readwise.all_books") : query_);
    searchButton->setIconVisible(false);
    searchButton->setChevron(true);
    searchButton->setValueCaption(true);
    const int searchHeight = ui::metrics::chrome::listActionHeight;
    searchButton->setFixedHeight(searchHeight);
    searchButton->setRule(Qt::BottomEdge);
    ui::readerStyle(
            searchButton,
            QString("QPushButton{min-height:%1px;max-height:%1px;border:0;padding:0;text-align:left;}")
                            .arg(searchHeight)
                    + ui::styles::font(ui::metrics::chrome::labelText));
    sheet.overlay->card()->rows()->insertWidget(1, searchButton);
    for (int index = 0; index < filtered.size(); ++index) {
        const auto &book = filtered[index];
        auto detail = book.author;
        if (book.hasProgress)
            detail += QStringLiteral(" · %1%").arg(book.progress * 100, 0, 'f', 1);
        sheet.list->add(QStringLiteral("readwiseBook%1").arg(index), book.title, detail);
        if (book.id == current_)
            sheet.list->setCurrent(index);
    }
    sheet.list->chosen = [this, filtered](int index) {
        if (index < 0 || index >= filtered.size())
            return;
        const auto id = filtered[index].id;
        const auto selected = download_ ? downloadChosen : chosen;
        dismiss();
        if (selected)
            selected(id);
    };
    auto *close = ui::makeButton(sheet.overlay->card(), sheet.overlay->card()->rows(),
                                 "readwiseBooksCancel", strings::get("common.cancel"), cancel);
    close->setFixedHeight(ui::metrics::chrome::actionHeight);
    ui::presentChoiceSheet(sheet.overlay, sheet.list);
}

void ReadwiseBookPicker::search()
{
    if (search_ || !makeKeyboard_)
        return;
    auto *dialog = new ui::ChoiceModal(host_, { { }, strings::get("readwise.search_title"), { } },
                                       { strings::get("common.cancel"), "readwiseSearchCancel" },
                                       { strings::get("readwise.search"), "readwiseSearchSubmit" });
    search_ = dialog;
    dialog->setObjectName("readwiseSearchDialog");
    dialog->setGeometry(host_->rect());
    dialog->setDimmed(true);
    auto *input = new ui::QueryEdit(dialog->card());
    input->setObjectName("readwiseSearchInput");
    input->setText(query_);
    input->setMaxLength(256);
    input->setMinimumHeight(ui::metrics::chrome::actionHeight);
    ui::readerStyle(
            input,
            QString("QLineEdit{border:%1px solid palette(mid);border-radius:0;padding:0;background:palette(window);color:palette(window-text);")
                            .arg(int(ui::metrics::control::border))
                    + ui::styles::font(ui::metrics::chrome::labelText) + "}");
    input->setTextMargins(ui::metrics::notice::cardMargins.left(), 0,
                          ui::metrics::notice::cardMargins.right(), 0);
    auto *row = new QWidget(dialog->card());
    row->setObjectName("readwiseSearchRow");
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(
            ui::metrics::notice::cardMargins.left(), ui::metrics::notice::cardMargins.top(),
            ui::metrics::notice::cardMargins.right(), ui::metrics::notice::cardGap);
    layout->addWidget(input);
    dialog->card()->rows()->insertWidget(1, row);
    dialog->setFocusProxy(input);
    const auto cancel = [this] { closeSearch(); };
    connect(dialog->secondaryButton(), &QPushButton::clicked, this, cancel);
    dialog->dismissed = cancel;
    keyboard_ = makeKeyboard_(dialog, input);
    keyboard_->setSubmitText(strings::get("readwise.search"));
    const QPointer<ui::ChoiceModal> editing(dialog);
    const auto finish = [this, input, editing] {
        if (!editing || search_ != editing || searchSubmitting_)
            return;
        searchSubmitting_ = true;
        query_ = input->text();
        // The same queued handoff used by the account editors keeps native
        // keyboard callbacks alive through their return.
        QTimer::singleShot(0, this, [this, editing] {
            if (!editing || search_ != editing)
                return;
            closeSearch();
            showChoices();
        });
    };
    keyboard_->submitted = finish;
    connect(dialog->primaryButton(), &QPushButton::clicked, this, finish);
    connect(input, &QLineEdit::returnPressed, this, finish);
    dialog->show();
    dialog->raise();
    input->setFocus();
    keyboard_->show();
    dialog->installEventFilter(this);
    placeSearch();
}

void ReadwiseBookPicker::placeSearch()
{
    if (!search_ || !keyboard_)
        return;
    keyboard_->place();
    const auto bounds = host_->window()->property("reader_keyboard_bounds").toRect();
    const int bottom = bounds.isEmpty() ? host_->height() / 2
                                        : host_->mapFrom(host_->window(), bounds.topLeft()).y();
    if (search_->card()->height() > bottom && host_->width() > host_->height()) {
        if (auto *row = search_->findChild<QWidget *>("readwiseSearchRow"))
            row->layout()->setContentsMargins(ui::metrics::notice::cardMargins.left(), 0,
                                              ui::metrics::notice::cardMargins.right(), 0);
        search_->card()->fitToWidth(host_->width() - 2 * int(ui::metrics::notice::sideClearance));
    }
    search_->setCardArea(QRect(0, 0, host_->width(), qMax(1, bottom)));
}

bool ReadwiseBookPicker::eventFilter(QObject *object, QEvent *event)
{
    if (search_ && event->type() == QEvent::Resize && object == search_)
        placeSearch();
    if (search_ && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()
                == "reader_keyboard_bounds")
        placeSearch();
    return QObject::eventFilter(object, event);
}
} // namespace kobalt::reader
