// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "CrashLocalization.h"
#include <cstring>

#include <windows.h>

// Crash UI localization policy / 崩溃界面本地化策略
//
// 中文：崩溃路径不能依赖 VPK、gameinfo 或动态资源，因此八种语言文本全部
// 编译进 tier0.dll。检测只读取 Windows UI language，区域变体归并到主语言，
// 未支持语言明确回退英文。返回对象是静态只读表，不分配、不抛异常，也不会
// 在崩溃时访问可能已卸载的内容系统。
// English: Crash reporting cannot depend on VPKs, gameinfo, or dynamic content,
// so all eight languages are compiled into tier0.dll. Windows UI language is
// grouped by primary language and unsupported locales fall back to English. The
// returned immutable tables allocate nothing and touch no unloadable content.

// Embedded crash translations / 内置崩溃翻译
//
// 中文：静态对象在首次崩溃前已由进程初始化，选择过程不需要文件 IO。
// 新语言必须补齐 BlueCrashLocalizedText 的每一个字段，不允许空指针。
// English: Static translations are initialized before a first crash and
// selection performs no file I/O. Every field in BlueCrashLocalizedText must be
// supplied when adding a language; null text is not accepted.

static const BlueCrashLocalizedText g_English =
{
    L"Blue Engine encountered an error and has been terminated",
    L"The engine has encountered a fatal error and cannot continue.",

    L"Reason",
    L"File",
    L"Function",
    L"Line",

    L"Exception Code",
    L"Exception Address",

    L"Crash log",
    L"Minidump",

    L"Press Enter or Esc to exit.",
    L"RECENT LOG",
    L"BASE ADDRESS      END ADDRESS       MODULE",
    L"PgUp/PgDn / Mouse wheel",
    L"(No recent log records.)",
    L"(Recent log snapshot unavailable.)",
    L"(Module information unavailable.)",
    L"Original error"
};

static const BlueCrashLocalizedText g_SimplifiedChinese =
{
    L"Blue Engine 发生错误已被终止",
    L"引擎遇到了致命错误，无法继续运行。",

    L"原因",
    L"文件",
    L"函数",
    L"行号",

    L"异常代码",
    L"异常地址",

    L"崩溃日志",
    L"小型转储",

    L"按 Enter 或 Esc 退出。",
    L"最近日志",
    L"模块基址          结束地址          模块",
    L"PgUp/PgDn / 鼠标滚轮",
    L"（暂无近期日志。）",
    L"（无法取得近期日志快照。）",
    L"（无法取得模块信息。）",
    L"原始错误"
};

static const BlueCrashLocalizedText g_TraditionalChinese =
{
    L"Blue Engine 發生錯誤已被終止",
    L"引擎遇到了致命錯誤，無法繼續執行。",

    L"原因",
    L"檔案",
    L"函式",
    L"行號",

    L"例外代碼",
    L"例外位址",

    L"崩潰記錄",
    L"小型傾印",

    L"按 Enter 或 Esc 離開。",
    L"最近記錄",
    L"模組基址          結束位址          模組",
    L"PgUp/PgDn / 滑鼠滾輪",
    L"（暫無近期記錄。）",
    L"（無法取得近期記錄快照。）",
    L"（無法取得模組資訊。）",
    L"原始錯誤"
};

static const BlueCrashLocalizedText g_Japanese =
{
    L"Blue Engine はエラーのため終了しました",
    L"エンジンで致命的なエラーが発生したため、続行できません。",

    L"理由",
    L"ファイル",
    L"関数",
    L"行",

    L"例外コード",
    L"例外アドレス",

    L"クラッシュログ",
    L"ミニダンプ",

    L"Enter または Esc を押して終了します。",
    L"最近のログ",
    L"ベースアドレス    終了アドレス      モジュール",
    L"PgUp/PgDn / マウスホイール",
    L"（最近のログはありません。）",
    L"（ログの取得に失敗しました。）",
    L"（モジュール情報を取得できません。）",
    L"元のエラー"
};

static const BlueCrashLocalizedText g_Korean =
{
    L"Blue Engine에 오류가 발생하여 종료되었습니다",
    L"엔진에 치명적인 오류가 발생하여 계속할 수 없습니다.",

    L"원인",
    L"파일",
    L"함수",
    L"줄",

    L"예외 코드",
    L"예외 주소",

    L"충돌 로그",
    L"미니덤프",

    L"Enter 또는 Esc 키를 눌러 종료하세요.",
    L"최근 로그",
    L"기본 주소         끝 주소           모듈",
    L"PgUp/PgDn / 마우스 휠",
    L"(최근 로그가 없습니다.)",
    L"(로그 스냅샷을 가져올 수 없습니다.)",
    L"(모듈 정보를 가져올 수 없습니다.)",
    L"원본 오류"
};

static const BlueCrashLocalizedText g_Russian =
{
    L"Blue Engine завершён из-за ошибки",
    L"В движке произошла критическая ошибка, продолжение невозможно.",

    L"Причина",
    L"Файл",
    L"Функция",
    L"Строка",

    L"Код исключения",
    L"Адрес исключения",

    L"Журнал сбоя",
    L"Минидамп",

    L"Нажмите Enter или Esc для выхода.",
    L"ПОСЛЕДНИЕ ЗАПИСИ",
    L"БАЗОВЫЙ АДРЕС     КОНЕЧНЫЙ АДРЕС    МОДУЛЬ",
    L"PgUp/PgDn / Колесо мыши",
    L"(Последних записей нет.)",
    L"(Снимок журнала недоступен.)",
    L"(Данные модулей недоступны.)",
    L"Исходная ошибка"
};

static const BlueCrashLocalizedText g_French =
{
    L"Blue Engine a rencontré une erreur et a été arrêté",
    L"Le moteur a rencontre une erreur fatale et ne peut pas continuer.",

    L"Raison",
    L"Fichier",
    L"Fonction",
    L"Ligne",

    L"Code d'exception",
    L"Adresse d'exception",

    L"Journal de crash",
    L"Minidump",

    L"Appuyez sur Entree ou Echap pour quitter.",
    L"JOURNAL RÉCENT",
    L"ADRESSE DE BASE   ADRESSE DE FIN    MODULE",
    L"PgUp/PgDn / Molette",
    L"(Aucune entrée récente.)",
    L"(Instantané du journal indisponible.)",
    L"(Informations des modules indisponibles.)",
    L"Erreur d’origine"
};

static const BlueCrashLocalizedText g_German =
{
    L"Blue Engine wurde wegen eines Fehlers beendet",
    L"Die Engine hat einen schwerwiegenden Fehler festgestellt und kann nicht fortgesetzt werden.",

    L"Grund",
    L"Datei",
    L"Funktion",
    L"Zeile",

    L"Ausnahmecode",
    L"Ausnahmeadresse",

    L"Absturzprotokoll",
    L"Minidump",

    L"Druecken Sie Enter oder Esc zum Beenden.",
    L"LETZTE PROTOKOLLE",
    L"BASISADRESSE      ENDADRESSE        MODUL",
    L"PgUp/PgDn / Mausrad",
    L"(Keine aktuellen Protokolle.)",
    L"(Protokollaufnahme nicht verfügbar.)",
    L"(Modulinformationen nicht verfügbar.)",
    L"Ursprünglicher Fehler"
};

BlueCrashLanguage BlueCrashLocalization::DetectSystemLanguage()
{
    // 先处理完整 LANGID，再按 primary language 覆盖常见区域变体。
    // Handle exact LANGID first, then regional variants by primary language.
    LANGID langId = GetUserDefaultUILanguage();

    WORD primary = PRIMARYLANGID(langId);
    WORD sub = SUBLANGID(langId);

    switch (primary)
    {
    case LANG_CHINESE:
        /*
            简体中文：
            zh-CN / zh-SG

            繁体中文：
            zh-TW / zh-HK / zh-MO
        */
        if (sub == SUBLANG_CHINESE_SIMPLIFIED ||
            sub == SUBLANG_CHINESE_SINGAPORE)
        {
            return BlueCrashLanguage::SimplifiedChinese;
        }

        return BlueCrashLanguage::TraditionalChinese;

    case LANG_JAPANESE:
        return BlueCrashLanguage::Japanese;

    case LANG_KOREAN:
        return BlueCrashLanguage::Korean;

    case LANG_RUSSIAN:
        return BlueCrashLanguage::Russian;

    case LANG_FRENCH:
        return BlueCrashLanguage::French;

    case LANG_GERMAN:
        return BlueCrashLanguage::German;

    case LANG_ENGLISH:
        return BlueCrashLanguage::English;

    default:
        return BlueCrashLanguage::English;
    }
}

const BlueCrashLocalizedText& BlueCrashLocalization::GetText(BlueCrashLanguage language)
{
    // 线程安全的函数局部静态变量把系统语言检测限制为进程一次。
    // Thread-safe local static initialization detects the system language once.
    switch (language)
    {
    case BlueCrashLanguage::SimplifiedChinese:
        return g_SimplifiedChinese;

    case BlueCrashLanguage::TraditionalChinese:
        return g_TraditionalChinese;

    case BlueCrashLanguage::Japanese:
        return g_Japanese;

    case BlueCrashLanguage::Korean:
        return g_Korean;

    case BlueCrashLanguage::Russian:
        return g_Russian;

    case BlueCrashLanguage::French:
        return g_French;

    case BlueCrashLanguage::German:
        return g_German;

    case BlueCrashLanguage::English:
    default:
        return g_English;
    }
}

const BlueCrashLocalizedText& BlueCrashLocalization::GetText(){return GetText(DetectSystemLanguage());}
namespace {
const std::wstring reasonTexts[8][15]={
    {L"Manual crash test (F8).", L"Invalid memory access.", L"The thread stack overflowed.", L"An unsupported CPU instruction was executed.", L"An integer division by zero occurred.", L"An unhandled native exception occurred.", L"An unrecoverable C++ error terminated execution.", L"A module reported a fatal error.", L"A required operation has not been implemented.", L"The physics constraint angular motor has not been implemented.", L"An invalid or null model was supplied.", L"A required model was not precached.", L"A string-table update moved backwards in time.", L"There is not enough memory to continue.", L"An internal error stopped the engine; see the original error below."},
    {L"手动崩溃测试（F8）。", L"访问了无效的内存地址。", L"线程堆栈溢出。", L"执行了不受支持的 CPU 指令。", L"发生整数除零错误。", L"发生未处理的原生异常。", L"发生无法恢复的 C++ 错误，执行已终止。", L"模块报告了致命错误。", L"所需的操作尚未实现。", L"物理约束角电机接口尚未实现。", L"传入了无效或为空的模型。", L"所需模型未进行预缓存。", L"字符串表的更新时间发生倒退。", L"可用内存不足，无法继续执行。", L"内部错误导致引擎停止，请查看下方原始错误。"},
    {L"手動崩潰測試（F8）。", L"存取了無效的記憶體位址。", L"執行緒堆疊溢位。", L"執行了不支援的 CPU 指令。", L"發生整數除以零錯誤。", L"發生未處理的原生例外。", L"發生無法復原的 C++ 錯誤，執行已終止。", L"模組回報了嚴重錯誤。", L"所需的操作尚未實作。", L"物理約束角馬達介面尚未實作。", L"傳入了無效或空白的模型。", L"所需模型尚未預先快取。", L"字串表的更新時間發生倒退。", L"可用記憶體不足，無法繼續執行。", L"內部錯誤導致引擎停止，請查看下方原始錯誤。"},
    {L"手動クラッシュテスト（F8）。", L"無効なメモリにアクセスしました。", L"スレッドのスタックがオーバーフローしました。", L"非対応の CPU 命令が実行されました。", L"整数のゼロ除算が発生しました。", L"未処理のネイティブ例外が発生しました。", L"回復不能な C++ エラーで実行が停止しました。", L"モジュールが致命的なエラーを報告しました。", L"必要な操作が実装されていません。", L"物理拘束の角度モーターが実装されていません。", L"無効または空のモデルが渡されました。", L"必要なモデルが事前キャッシュされていません。", L"文字列表の更新時刻が逆行しました。", L"メモリ不足のため続行できません。", L"内部エラーで停止しました。以下の元のエラーを確認してください。"},
    {L"수동 충돌 테스트(F8)입니다.", L"잘못된 메모리에 접근했습니다.", L"스레드 스택이 넘쳤습니다.", L"지원되지 않는 CPU 명령을 실행했습니다.", L"정수를 0으로 나누었습니다.", L"처리되지 않은 네이티브 예외가 발생했습니다.", L"복구할 수 없는 C++ 오류로 실행이 중단되었습니다.", L"모듈이 치명적인 오류를 보고했습니다.", L"필요한 작업이 구현되지 않았습니다.", L"물리 제약의 각도 모터가 구현되지 않았습니다.", L"잘못되었거나 빈 모델이 전달되었습니다.", L"필요한 모델이 미리 캐시되지 않았습니다.", L"문자열 테이블의 갱신 시간이 역행했습니다.", L"메모리가 부족하여 계속할 수 없습니다.", L"내부 오류로 중단되었습니다. 아래 원본 오류를 확인하세요."},
    {L"Ручной тест сбоя (F8).", L"Обращение к недопустимой памяти.", L"Переполнение стека потока.", L"Выполнена неподдерживаемая инструкция CPU.", L"Целочисленное деление на ноль.", L"Необработанное системное исключение.", L"Выполнение остановлено из-за неисправимой ошибки C++.", L"Модуль сообщил о критической ошибке.", L"Необходимая операция ещё не реализована.", L"Угловой двигатель физического ограничения не реализован.", L"Передана недопустимая или пустая модель.", L"Необходимая модель не была предварительно загружена.", L"Время обновления таблицы строк пошло назад.", L"Недостаточно памяти для продолжения.", L"Движок остановлен из-за внутренней ошибки. Исходная ошибка указана ниже."},
    {L"Test de plantage manuel (F8).", L"Accès à une adresse mémoire non valide.", L"Débordement de la pile du thread.", L"Une instruction CPU non prise en charge a été exécutée.", L"Une division entière par zéro a eu lieu.", L"Une exception native non gérée est survenue.", L"Une erreur C++ irrécupérable a arrêté l’exécution.", L"Un module a signalé une erreur fatale.", L"Une opération nécessaire n’est pas encore implémentée.", L"Le moteur angulaire de contrainte physique n’est pas implémenté.", L"Un modèle non valide ou nul a été transmis.", L"Un modèle requis n’a pas été préchargé.", L"La date de mise à jour de la table de chaînes a reculé.", L"La mémoire disponible est insuffisante.", L"Une erreur interne a arrêté le moteur. Voir l’erreur d’origine ci-dessous."},
    {L"Manueller Absturztest (F8).", L"Zugriff auf eine ungültige Speicheradresse.", L"Der Thread-Stapel ist übergelaufen.", L"Eine nicht unterstützte CPU-Anweisung wurde ausgeführt.", L"Eine Ganzzahl wurde durch null geteilt.", L"Eine unbehandelte native Ausnahme ist aufgetreten.", L"Ein nicht behebbarer C++-Fehler hat die Ausführung beendet.", L"Ein Modul hat einen schwerwiegenden Fehler gemeldet.", L"Eine erforderliche Operation ist noch nicht implementiert.", L"Der Winkelmotor der Physik-Beschränkung ist noch nicht implementiert.", L"Ein ungültiges oder leeres Modell wurde übergeben.", L"Ein erforderliches Modell wurde nicht vorgeladen.", L"Die Aktualisierungszeit der Zeichenfolgentabelle ist rückwärts gelaufen.", L"Es ist nicht genügend Speicher verfügbar.", L"Ein interner Fehler hat die Engine gestoppt. Der ursprüngliche Fehler steht unten."}
};
unsigned ReasonIndex(const char* raw,uint32_t code){
    const char* text=raw?raw:"";
    switch(code){case 0xC0000005:return 1;case 0xC00000FD:return 2;case 0xC000001D:return 3;case 0xC0000094:return 4;case 0xC0000017:return 13;}
    if(strstr(text,"Manual crash test triggered by F8"))return 0;
    if(strstr(text,"Constraint angular motor"))return 9;
    if(strstr(text,"Foreign/null model"))return 10;
    if(strstr(text,"not precached"))return 11;
    if(strstr(text,"String-table tick moved backwards"))return 12;
    if(strstr(text,"not been implemented") || strstr(text,"Unimplemented"))return 8;
    if(strstr(text,"std::terminate"))return 6;
    if(strstr(text,"fatal process exit"))return 7;
    if(strstr(text,"Unhandled native exception"))return 5;
    return 14;
}
}
const std::wstring& BlueCrashLocalization::GetReasonText(const char* reason,uint32_t code,BlueCrashLanguage language){
    unsigned lang=static_cast<unsigned>(language);if(lang>=8)lang=0;
    return reasonTexts[lang][ReasonIndex(reason,code)];
}
const std::wstring& BlueCrashLocalization::GetReasonText(const char* reason,uint32_t code){return GetReasonText(reason,code,DetectSystemLanguage());}
