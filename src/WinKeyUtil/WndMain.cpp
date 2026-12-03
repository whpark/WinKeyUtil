#include "pch.h"
#include "WndMain.h"
#include "WOL.h"
#include "DlgAbout.h"

using namespace std::literals;

xWndMain::xWndMain(QWidget* parent) : QMainWindow(parent) {
	ui.setupUi(this);

	LoadSettings();

	// Keys
	connect(ui.chkVolumeKey, &QCheckBox::toggled, this, [this](bool b) { keyhook::g_options.bVolumeKey = b; SaveSettings(); });
	connect(ui.chkAutoShift, &QCheckBox::toggled, this, [this](bool b) { keyhook::g_options.bAutoShift = b; SaveSettings(); });
	connect(ui.chkMouseJump, &QCheckBox::toggled, this, [this](bool b) { keyhook::g_options.bMouseJump = b; SaveSettings(); });
	connect(ui.spinMinRepeat, &QSpinBox::valueChanged, this, [this](int v) { keyhook::g_options.minRepeatCount = v; SaveSettings(); });

	// Receiver
	connect(ui.chkReceiver, &QCheckBox::toggled, this, &xWndMain::SaveSettings);
	connect(ui.edtHost, &QLineEdit::editingFinished, this, [this] { m_receiver.m_host = ui.edtHost->text().trimmed().toStdString(); SaveSettings(); });
	connect(ui.cmbZone, &QComboBox::currentIndexChanged, this, [this](int i) {
		m_receiver.m_zone = i == 0 ? xReceiver::eZone::main : xReceiver::eZone::zone2;
		SaveSettings();
		ReceiverVolume(0);
	});
	connect(ui.btnVolumeUp, &QPushButton::clicked, this, [this] { ReceiverVolume(+10); });
	connect(ui.btnVolumeDown, &QPushButton::clicked, this, [this] { ReceiverVolume(-10); });
	connect(ui.btnPowerOn, &QPushButton::clicked, this, [this] { ReceiverPower(true); });
	connect(ui.btnPowerOff, &QPushButton::clicked, this, [this] { ReceiverPower(false); });

	// WOL
	connect(ui.btnWakeUp, &QPushButton::clicked, this, &xWndMain::WakeOnLan);
	connect(ui.edtMAC, &QLineEdit::editingFinished, this, &xWndMain::SaveSettings);
	connect(ui.edtBroadcast, &QLineEdit::editingFinished, this, &xWndMain::SaveSettings);

	// Key Generator
	connect(ui.chkGenerate, &QCheckBox::toggled, this, &xWndMain::SetGenerator);
	connect(ui.spinInterval, &QSpinBox::valueChanged, this, [this](int sec) {
		m_timerGenerator.setInterval(sec * 1000);
		SaveSettings();
	});
	connect(&m_timerGenerator, &QTimer::timeout, this, [this] {
		bool bLocked = IsWindowsLocked();
	#ifdef _DEBUG
		auto t = std::chrono::system_clock::now();
		auto t0 = std::chrono::current_zone()->to_local(t);
		OutputDebugStringA(std::format("{} : -- {} --\r\n", t0, bLocked ? "Locked" : "unlocked").c_str());
	#endif
		if (bLocked) {
			return;
		}
		keyhook::SendKey(VK_VOLUME_DOWN, 0);
	});

	// IME Indicator
	auto applyIme = [this] { ApplyImeIndicator(); SaveSettings(); };
	connect(ui.chkImeIndicator, &QCheckBox::toggled, this, applyIme);
	connect(ui.chkImeShowEnglish, &QCheckBox::toggled, this, applyIme);
	connect(ui.spinImeOpacity, &QSpinBox::valueChanged, this, applyIme);
	connect(ui.spinImeInterval, &QSpinBox::valueChanged, this, applyIme);
	connect(ui.spinImeX, &QSpinBox::valueChanged, this, applyIme);
	connect(ui.spinImeY, &QSpinBox::valueChanged, this, applyIme);
	connect(ui.spinImeSize, &QSpinBox::valueChanged, this, applyIme);
	connect(ui.chkImeHideTyping, &QCheckBox::toggled, this, applyIme);
	connect(ui.spinImeHideTyping, &QSpinBox::valueChanged, this, applyIme);
	auto pickImeColor = [this, applyIme](QColor& color, QString const& title) {
		auto c = QColorDialog::getColor(color, this, title);
		if (!c.isValid())
			return;
		color = c;
		applyIme();
	};
	connect(ui.btnImeColor, &QPushButton::clicked, this, [this, pickImeColor] { pickImeColor(m_colorIme, "IME Indicator Background (Korean)"); });
	connect(ui.btnImeColorEnglish, &QPushButton::clicked, this, [this, pickImeColor] { pickImeColor(m_colorImeEnglish, "IME Indicator Background (English)"); });
	ApplyImeIndicator();

	connect(ui.btnAbout, &QPushButton::clicked, this, &xWndMain::ShowAbout);
	connect(ui.btnQuit, &QPushButton::clicked, this, &xWndMain::Quit);

	// Tray
	auto* menu = new QMenu(this);
	menu->addAction("Show Window", this, &xWndMain::ShowAndActivate);
	menu->addSeparator();
	menu->addAction("Receiver Power On", this, [this] { ReceiverPower(true); });
	menu->addAction("Receiver Standby", this, [this] { ReceiverPower(false); });
	menu->addAction("Receiver Volume Up", this, [this] { ReceiverVolume(+10); });
	menu->addAction("Receiver Volume Down", this, [this] { ReceiverVolume(-10); });
	menu->addSeparator();
	auto* actAutoShift = menu->addAction("Auto Shift");
	actAutoShift->setCheckable(true);
	connect(menu, &QMenu::aboutToShow, this, [this, actAutoShift] { actAutoShift->setChecked(ui.chkAutoShift->isChecked()); });
	connect(actAutoShift, &QAction::triggered, ui.chkAutoShift, &QCheckBox::setChecked);
	menu->addSeparator();
	menu->addAction("About...", this, &xWndMain::ShowAbout);
	menu->addAction("Quit", this, &xWndMain::Quit);
	m_tray.setIcon(windowIcon());
	m_tray.setToolTip("WinKeyUtil");
	m_tray.setContextMenu(menu);
	connect(&m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
		if (reason == QSystemTrayIcon::DoubleClick)
			ShowAndActivate();
	});
	m_tray.show();

	if (!keyhook::Install([this](keyhook::eEvent e) { OnHookEvent(e); }))
		ui.statusBar->showMessage("Failed to install keyboard hook");

	if (ui.chkReceiver->isChecked())
		ReceiverVolume(0);
}

xWndMain::~xWndMain() {
	keyhook::Uninstall();
}

void xWndMain::LoadSettings() {
	auto& opt = keyhook::g_options;
	QSignalBlocker b1(ui.chkVolumeKey), b2(ui.chkAutoShift), b3(ui.chkMouseJump), b4(ui.spinMinRepeat), b5(ui.cmbZone), b6(ui.spinInterval);

	opt.bVolumeKey = m_reg.value("misc/SendSpeakerVolumeKey", true).toBool();
	opt.bAutoShift = m_reg.value("misc/AutoShift", true).toBool();
	opt.bMouseJump = m_reg.value("misc/MouseJump", true).toBool();
	opt.minRepeatCount = std::clamp(m_reg.value("misc/MinRepeatCount", 2).toInt(), 2, 100);
	ui.chkVolumeKey->setChecked(opt.bVolumeKey);
	ui.chkAutoShift->setChecked(opt.bAutoShift);
	ui.chkMouseJump->setChecked(opt.bMouseJump);
	ui.spinMinRepeat->setValue(opt.minRepeatCount);

	ui.chkReceiver->setChecked(m_reg.value("receiver/Enabled", true).toBool());
	m_receiver.m_host = m_reg.value("receiver/Host", QString::fromStdString(m_receiver.m_host)).toString().toStdString();
	m_receiver.m_zone = m_reg.value("receiver/Zone", 0).toInt() == 0 ? xReceiver::eZone::main : xReceiver::eZone::zone2;
	ui.edtHost->setText(QString::fromStdString(m_receiver.m_host));
	ui.cmbZone->setCurrentIndex((int)m_receiver.m_zone);

	ui.edtMAC->setText(m_reg.value("wol/MAC").toString());
	ui.edtBroadcast->setText(m_reg.value("wol/Broadcast", "192.168.10.255").toString());

	ui.spinInterval->setValue(m_reg.value("generator/Interval", 230).toInt());
	m_timerGenerator.setInterval(ui.spinInterval->value() * 1000);

	QSignalBlocker b7(ui.chkImeIndicator), b8(ui.spinImeOpacity), b9(ui.spinImeInterval), b10(ui.spinImeX), b11(ui.spinImeY);
	QSignalBlocker b12(ui.chkImeShowEnglish), b13(ui.spinImeSize), b14(ui.chkImeHideTyping), b15(ui.spinImeHideTyping);
	ui.chkImeIndicator->setChecked(m_reg.value("ime/Enabled", true).toBool());
	ui.chkImeShowEnglish->setChecked(m_reg.value("ime/ShowEnglish", true).toBool());
	m_colorIme = QColor::fromString(m_reg.value("ime/Background", "#000080").toString());
	if (!m_colorIme.isValid())
		m_colorIme = QColor(0, 0, 128);
	m_colorImeEnglish = QColor::fromString(m_reg.value("ime/BackgroundEnglish", "#606060").toString());
	if (!m_colorImeEnglish.isValid())
		m_colorImeEnglish = QColor(96, 96, 96);
	ui.spinImeOpacity->setValue(m_reg.value("ime/Opacity", 80).toInt());
	ui.spinImeInterval->setValue(m_reg.value("ime/Interval", 100).toInt());
	ui.spinImeX->setValue(m_reg.value("ime/OffsetX", 0).toInt());
	ui.spinImeY->setValue(m_reg.value("ime/OffsetY", 2).toInt());
	ui.spinImeSize->setValue(m_reg.value("ime/Size", 20).toInt());
	ui.chkImeHideTyping->setChecked(m_reg.value("ime/HideOnTyping", false).toBool());
	ui.spinImeHideTyping->setValue(m_reg.value("ime/HideOnTypingMs", 1000).toInt());
}

void xWndMain::SaveSettings() {
	m_reg.setValue("misc/SendSpeakerVolumeKey", ui.chkVolumeKey->isChecked());
	m_reg.setValue("misc/AutoShift", ui.chkAutoShift->isChecked());
	m_reg.setValue("misc/MouseJump", ui.chkMouseJump->isChecked());
	m_reg.setValue("misc/MinRepeatCount", ui.spinMinRepeat->value());
	m_reg.setValue("receiver/Enabled", ui.chkReceiver->isChecked());
	m_reg.setValue("receiver/Host", ui.edtHost->text().trimmed());
	m_reg.setValue("receiver/Zone", ui.cmbZone->currentIndex());
	m_reg.setValue("wol/MAC", ui.edtMAC->text().trimmed());
	m_reg.setValue("wol/Broadcast", ui.edtBroadcast->text().trimmed());
	m_reg.setValue("generator/Interval", ui.spinInterval->value());
	m_reg.setValue("ime/Enabled", ui.chkImeIndicator->isChecked());
	m_reg.setValue("ime/ShowEnglish", ui.chkImeShowEnglish->isChecked());
	m_reg.setValue("ime/Background", m_colorIme.name());
	m_reg.setValue("ime/BackgroundEnglish", m_colorImeEnglish.name());
	m_reg.setValue("ime/Opacity", ui.spinImeOpacity->value());
	m_reg.setValue("ime/Interval", ui.spinImeInterval->value());
	m_reg.setValue("ime/OffsetX", ui.spinImeX->value());
	m_reg.setValue("ime/OffsetY", ui.spinImeY->value());
	m_reg.setValue("ime/Size", ui.spinImeSize->value());
	m_reg.setValue("ime/HideOnTyping", ui.chkImeHideTyping->isChecked());
	m_reg.setValue("ime/HideOnTypingMs", ui.spinImeHideTyping->value());
}

void xWndMain::ApplyImeIndicator() {
	auto showColor = [](QPushButton* btn, QColor const& color) {
		btn->setText(color.name());
		btn->setStyleSheet(QString("background-color: %1; color: %2;").arg(color.name(), color.lightness() < 128 ? "white" : "black"));
	};
	showColor(ui.btnImeColor, m_colorIme);
	showColor(ui.btnImeColorEnglish, m_colorImeEnglish);
	ui.btnImeColorEnglish->setEnabled(ui.chkImeShowEnglish->isChecked());
	m_ime.SetBackground(m_colorIme, m_colorImeEnglish);
	m_ime.SetOpacity(ui.spinImeOpacity->value() / 100.0);
	m_ime.SetInterval(ui.spinImeInterval->value());
	m_ime.SetShowEnglish(ui.chkImeShowEnglish->isChecked());
	m_ime.SetOffset({ ui.spinImeX->value(), ui.spinImeY->value() });
	m_ime.SetBoxSize(ui.spinImeSize->value());
	m_ime.SetHideOnTyping(ui.chkImeHideTyping->isChecked(), ui.spinImeHideTyping->value());
	ui.spinImeHideTyping->setEnabled(ui.chkImeHideTyping->isChecked());
	m_ime.SetEnabled(ui.chkImeIndicator->isChecked());
}

void xWndMain::OnHookEvent(keyhook::eEvent e) {
	using keyhook::eEvent;
	switch (e) {
	case eEvent::KeyTouched:
		// restart idle countdown
		if (m_timerGenerator.isActive())
			m_timerGenerator.start();
		break;
	case eEvent::VolumeUp:
	case eEvent::VolumeDown:
		// network I/O must not run inside the hook
		QMetaObject::invokeMethod(this, [this, bUp = e == eEvent::VolumeUp] { SendVolume(bUp); }, Qt::QueuedConnection);
		break;
	case eEvent::GeneratorOn:
	case eEvent::GeneratorOff:
		QMetaObject::invokeMethod(ui.chkGenerate, [this, b = e == eEvent::GeneratorOn] { ui.chkGenerate->setChecked(b); SetGenerator(b); }, Qt::QueuedConnection);
		break;
	case eEvent::WakeOnLan:
		QMetaObject::invokeMethod(this, [this] { WakeOnLan(); }, Qt::QueuedConnection);
		break;
	case eEvent::Typing:
		QMetaObject::invokeMethod(this, [this] { m_ime.OnTyping(); }, Qt::QueuedConnection);
		break;
	}
}

void xWndMain::SendVolume(bool bUp) {
	if (ui.chkReceiver->isChecked()) {
		ReceiverVolume(bUp ? +10 : -10);
		return;
	}
	keyhook::SendKey(bUp ? VK_VOLUME_UP : VK_VOLUME_DOWN, 0);
}

void xWndMain::ReceiverVolume(int diff) {
	m_worker.Push([this, receiver = m_receiver, diff] {
		auto volume = receiver.ChangeVolume(diff);
		QMetaObject::invokeMethod(this, [this, volume] { OnReceiverVolume(volume); }, Qt::QueuedConnection);
	});
}

void xWndMain::ReceiverPower(bool bOn) {
	m_worker.Push([this, receiver = m_receiver, bOn] {
		if (!receiver.Power(bOn))
			QMetaObject::invokeMethod(this, [this] { ui.statusBar->showMessage("Receiver : no response", 3000); }, Qt::QueuedConnection);
	});
}

void xWndMain::OnReceiverVolume(std::optional<int> volume) {
	if (!volume) {
		ui.statusBar->showMessage("Receiver : no response", 3000);
		return;
	}
	auto str = QString::number(*volume / 10., 'f', 1);
	if (ui.lblVolume->text() != str) {
		ui.lblVolume->setText(str);
		m_box.ShowText(str);
	}
}

void xWndMain::WakeOnLan() {
	SaveSettings();
	std::string err;
	if (SendWakeOnLan(ui.edtMAC->text().trimmed().toStdString(), ui.edtBroadcast->text().trimmed().toStdString(), &err)) {
		m_box.ShowText("WOL");
		ui.statusBar->showMessage("WOL packet sent", 3000);
	}
	else {
		ui.statusBar->showMessage("WOL : " + QString::fromStdString(err), 5000);
		m_box.ShowText("WOL failed");
	}
}

void xWndMain::SetGenerator(bool bOn) {
	if (bOn == m_timerGenerator.isActive())
		return;
	if (bOn)
		m_timerGenerator.start();
	else
		m_timerGenerator.stop();
	m_box.ShowText(bOn ? "VolDn" : "off");
}

void xWndMain::ShowAndActivate() {
	showNormal();
	raise();
	activateWindow();
}

void xWndMain::ShowAbout() {
	xDlgAbout dlg(this);
	dlg.exec();
}

void xWndMain::Quit() {
	m_bQuit = true;
	close();
	//qApp->quit();
}

bool xWndMain::IsWindowsLocked() {
	WTSINFOEXW* info{};
	DWORD size{};
	if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, (LPWSTR*)&info, &size)) {
		bool bLocked = info->Data.WTSInfoExLevel1.SessionFlags == WTS_SESSIONSTATE_LOCK;
		WTSFreeMemory(info);
		return bLocked;
	}
	return false;
}

void xWndMain::closeEvent(QCloseEvent* event) {
#ifdef _DEBUG
	m_bQuit = true;
#else
	// Shift + close button : quit app instead of minimizing to tray
	if (QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier)
		m_bQuit = true;
#endif
	if (!m_bQuit and m_tray.isVisible()) {
		// minimize to tray
		hide();
		event->ignore();
		return;
	}
	SaveSettings();
	QMainWindow::closeEvent(event);
	qApp->quit();
}

