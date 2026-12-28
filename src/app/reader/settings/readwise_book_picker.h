#pragma once
#include "platform/api/keyboard_controller.h"
#include "sync/readwise.h"
#include "ui/dialogs/choice_modal.h"
#include <QObject>
#include <QPointer>

namespace kobalt::reader {
class ReadwiseBookPicker final : public QObject
{
public:
    ReadwiseBookPicker(QWidget *host, KeyboardFactory keyboard);
    ~ReadwiseBookPicker() override;
    void open(QVector<readwise::Book> books, const QString &current, const QString &query,
              bool download = false);
    void dismiss();
    std::function<void(const QString &)> chosen;
    std::function<void(const QString &)> downloadChosen;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void showChoices();
    void search();
    void closeChoices();
    void closeSearch();
    void placeSearch();
    QWidget *host_;
    KeyboardFactory makeKeyboard_;
    std::unique_ptr<KeyboardController> keyboard_;
    QVector<readwise::Book> books_;
    QString current_, query_;
    bool download_ = false;
    bool searchSubmitting_ = false;
    QPointer<ui::ModalOverlay> choices_;
    QPointer<ui::ChoiceModal> search_;
};
} // namespace kobalt::reader
