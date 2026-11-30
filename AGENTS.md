## OACS Repo Workflow

For any non-trivial work in this repository, including form parser changes,
schema/XSD changes, corpus experiments, platform export/rebuild checks,
platform-library inspection, documentation changes, and release work, use OACS
as the durable project memory, context, and evidence surface.

OACS is mandatory for parser and platform work. Do not treat chat history,
local recollection, or unrecorded terminal output as durable project state. If
work changes behavior, tests a platform hypothesis, rejects an approach, or
finds a blocker, it must leave an OACS evidence trail and checkpoint.

Required sequence:

1. State the task scope and explicit acceptance criteria (`AC1`, `AC2`, ...)
   before implementation.
2. Export repo-local ACS state before using ACS:
   `export OACS_DB="$PWD/.agent/oacs/oacs.db"`.
   Local development stores may use OACS `local_unlocked` key material.
3. Check the OACS consumer pack before substantial OACS-dependent work:
   `acs --version`.
4. Query durable memory first, then build or inspect fresh context:
   `acs memory query --query "<task intent>" --scope project --json` and
   `acs context build --intent "<task intent>" --scope project --json`.
5. Treat command outputs, Docker checks, OACS/MCP results, runtime checks,
   failed experiments, and rejected hypotheses as evidence with
   `acs tool ingest-result ...`.
6. Promote verified reusable conclusions with `acs memory propose`,
   `acs memory commit`, and `acs memory sharpen`.
   Evidence refs must be attached to the memory record with
   `acs memory sharpen <mem_...> --evidence <ev_...> --json`; writing
   `Evidence: ev_...` only inside the memory text is not enough. Standalone
   tool-result evidence and text-only evidence mentions do not enter future
   `ContextCapsule.evidence_refs`, so later agents may lose proof and repeat
   already-settled investigations.
7. Record a checkpoint for each completed, partial, or blocked iteration with
   outcome, PASS/FAIL/PARTIAL acceptance criteria, evidence refs, remaining
   risk, and next step:
   `acs checkpoint add ... --evidence <ev_...> --json`.
8. Before every commit, inspect staged changes and generated files for
   non-project information and
   sensitive data: no private EPF/ERF files, customer dumps, local host paths,
   `.env`, OACS DB files, `nethasp.ini` contents, credentials, tokens, license
   data, platform archives, local volumes, or unrelated artifacts.
9. Close each completed work iteration with a focused commit after checks pass.
    If there are unrelated dirty files, leave them unstaged and mention that
    they were not part of the iteration.

Hard rules:

- Do not claim completion unless every acceptance criterion is `PASS`.
- Do not claim completion unless current verification, OACS evidence, and an
  OACS checkpoint exist for the iteration.
- Do not hide partial work behind successful unrelated checks. If build,
  platform validation, or object-model serialization is incomplete, say
  `PARTIAL` or `BLOCKED`, record it in OACS, and state the next concrete step.
- Current code and current command results are the source of truth, not prior
  chat claims.
- Parser, serializer, XSD, and platform-library claims must cite current
  evidence from OACS or a command run in the current iteration. If evidence is
  stale, rerun the check or downgrade the claim.
- Durable project memory that should guide future work must have non-empty
  `evidence_refs` when it is evidence-backed. After sharpening important
  memory, verify it with `acs memory query ... --json` or
  `acs evidence inspect <ev_...> --json`; do not rely on evidence ids embedded
  only in prose.
- Keep secrets out of OACS: no customer file paths, EPF payloads, ITS
  credentials, license data, `nethasp.ini` contents, platform archives, full
  help dumps, or local host paths.
- Do not read, print, or commit `.agent/oacs/key.json`,
  `.agent/oacs/unlocked.key`, `.agent/oacs`, `.oacs`, local databases,
  passphrases, or private agent state.
- Keep private processors and generated exports out of git. Use ignored
  `scan-output/`, `work/`, or `/tmp` for corpus experiments.
- Start each corpus/platform experiment iteration from a clean `scan-output/`
  directory. Remove stale ignored artifacts before producing new reports so
  current evidence cannot be confused with previous runs.
- Prefer platform `ibcmd` for export/import/rebuild validation. Do not route
  this repository's parser work through `vrunner` unless a task explicitly
  requires that separate tool.
- For ordinary Form.bin validity, prefer strict Designer
  `/DumpExternalDataProcessorOrReportToFiles` validation via
  `tools/platform_validate_epf.sh`; metadata-only load/check results are not
  enough to prove the form stream opens correctly.
- Do not commit generated private reports from `scan-output/`, copied platform
  libraries, DMF jars, platform archives, local database directories, or
  extracted customer configuration trees.
- If a command fails because the local environment lacks license, container, or
  platform prerequisites, ingest the failure as evidence and checkpoint the
  blocked state instead of silently skipping validation.

## Последовательная работа над обычными формами

Держи в фокусе полный рабочий цикл. Загрузи бинарную форму в объектную
модель, выгрузи именованный XML, внеси правку, собери новый BIN автономно
и открой его в Designer. Повторная выгрузка должна подтвердить правку,
сохранность остального дерева формы, модуля и ресурсов.

1. **Восстанови текущий шаг.** Перед продолжением сверь рабочее дерево,
   последний коммит и контрольную точку OACS. Зафиксируй место, где
   нарушается полный цикл, применимые типы контролов и одну гипотезу
   о причине. Определи, какое наблюдение подтвердит или опровергнет её.
   Используй прежние эксперименты как исходные данные. Повторяй их при
   изменении кода, образца, условий или проверяемого утверждения.
2. **Проверь форму сверху вниз.** Сначала проверь общую загрузку и связи
   владельцев. Для затронутых типов проходи целый контрол, включая
   обязательные, общие и специфические свойства, умолчания, привязки,
   обработчики и дочерние объекты. Собирай диагностические сообщения
   по всем доступным веткам. Рассматривай отдельное свойство в рамках
   этой проверки и сохраняй условия, при которых оно влияет на форму.
3. **Доведи открытую проверку.** Воспроизведи причину, исправь общий
   механизм в существующем владельце кода и проверь результат на тех же
   образцах. Смену направления обоснуй результатом текущей проверки или
   новым указанием пользователя. Соседние отказы записывай в контрольную
   точку и возвращайся к ним в порядке их влияния на полный цикл.
4. **Останови повтор.** Если снова возникает тот же тип ошибки или
   предлагается очередная правка в уже исследованном месте, сначала
   найди прошлый результат и сформулируй, какой новой информации не
   хватает. До правки получи проверку, которая различает старое и новое
   объяснения. Очередной отказ сам по себе не меняет приоритет.
5. **Сравни результаты и зафиксируй следующий шаг.** Указывай отдельно
   формы с предупреждениями, полные автономные циклы и циклы с правкой
   и повторным открытием в Designer. Для сравнения используй одинаковый
   набор форм и критерии. В OACS сохрани проверенный результат, открытые
   ограничения и один следующий шаг. При возобновлении начинай с него.

## Ordinary Form Target Architecture / Целевая архитектура обычных форм

### English

This repository builds a Git-friendly source representation for 1C ordinary
forms. The goal is to make ordinary forms look and behave like managed forms in
source control:

```text
Forms/<FormName>/Ext/Form.xml
Forms/<FormName>/Ext/Form/Module.bsl
Forms/<FormName>/Ext/Form/Items/<ElementName>/Picture.gif
```

`Form.xml` is the public editable object model. It must contain named form
objects and properties: `Form`, `Title`, `Attributes`, `Events`, `Commands`,
`ChildItems`, `Page`, `Panel`, `Button`, `LabelDecoration`,
`PictureDecoration`, `InputField`, `Position`, `Bindings`, and other
platform-derived control/property names. Public `Form.xml` declares
`ordinaryFormVersion="2.*"` and uses managed-form-style `ChildItems` nesting. Events/actions should live on the
form or the concrete control where the platform exposes them. It should be
understandable to a 1C developer in the same way managed-form XML is
understandable.

The ordinary form binary internals are implementation details. The parser and
writer may internally decode and encode 1C list-stream/bracket data. Platform
symbols known from 8.2.19 as `cf_form_controls8`,
`cf_form_controls_position8`, and `cf_form_controls_info8` identify
ordinary-control payload formats in the platform mechanism. Treat them as
internal codec evidence, not as public XML.

Hard product boundary: the product is a platform-like `OrdinaryForm` object
graph with `GetPropVal`/`SetPropVal`, default handling, explicit properties,
attributes, commands, events, child items, typed values, module text, and
picture properties. `Form.bin` is only a container around the serialized form
stream and module stream. Base-backed rebuilds, baseline diffs, patch workers,
raw/list-stream preservation, hidden raw object models, and compatibility
profiles are diagnostic/research surfaces only. Do not expand them as the
release path. When XML cannot rebuild a value, add the missing named
`OrdinaryForm` concept and descriptor-backed serializer instead of patching a
baseline payload. The durable contract is documented in
`docs/ordinary-form-target-contract.md`.

Hard public XML rule: never expose raw or indexed platform data under any name.
Do not add `ObjectModel`, `ListStream`, `BracketStream`, `FormBin`,
`LogicalStream`, `RawBracket`, `PlatformRecords`, `Field kind="list"`,
`Field kind="atom"`, base64 source streams, binary placeholders, or any
equivalent renamed dump/fallback/lossless structure. Passing platform validation
is not enough if the public XML is just a renamed raw stream dump.

If a low-level value is required for correct rebuild, promote it into a named,
schema-backed object-model concept: a control, type-specific property,
type-specific event, binding, picture reference, type descriptor, or other
platform-derived public property. The serializer must map that named XML back
to the internal platform list-stream representation and then write
ListOutStream/Form.bin.

### Русский

Этот репозиторий делает человекочитаемое и удобное для Git представление
обычных форм 1С. Цель - чтобы обычные формы в исходниках выглядели и
использовались максимально похоже на управляемые формы:

```text
Forms/<ИмяФормы>/Ext/Form.xml
Forms/<ИмяФормы>/Ext/Form/Module.bsl
Forms/<ИмяФормы>/Ext/Form/Items/<ИмяЭлемента>/Picture.gif
```

`Form.xml` - это публичная редактируемая объектная модель. В нем должны быть
именованные объекты и свойства формы: `Form`, `Title`, `Attributes`, `Events`,
`Commands`, `ChildItems`, `Page`, `Panel`, `Button`, `LabelDecoration`,
`PictureDecoration`, `InputField`, `Position`, `Bindings` и другие имена
контролов/свойств. Публичный `Form.xml` объявляет `ordinaryFormVersion="2.*"`
и использует вложение `ChildItems` в стиле управляемой формы. Публичный XML
использует единый английский словарь; русские платформенные имена свойств,
событий, типов и контролов хранятся в `OrdinaryFormPalette.xsd` через
`xs:annotation/xs:appinfo`. Отдельные mapping-файлы для этого слоя не нужны.
События/действия должны лежать на форме или конкретном контроле, где их
показывает платформа. Публичный XML и служебные знания валидируются отдельными
схемными слоями: форма, элементы формы, типы/значения и структура
конфигурации платформы. Такой XML должен быть понятен разработчику 1С примерно
так же, как понятен XML управляемой формы.

Внутренности обычной `Form.bin` - это деталь реализации. Парсер и writer могут
внутри разбирать и собирать list-stream/скобкоформат 1С. Платформенные символы
8.2.19 `cf_form_controls8`, `cf_form_controls_position8`,
`cf_form_controls_info8` являются идентификаторами форматов payload обычных
контролов в типовом механизме платформы. Их нужно считать внутренним
свидетельством codec-слоя, а не публичным XML.

Жесткая граница продукта: продуктом является платформоподобный объект
`OrdinaryForm` с `GetPropVal`/`SetPropVal`, default-значениями, явно заданными
свойствами, реквизитами, командами, событиями, дочерними элементами,
типизированными значениями, текстом модуля и свойствами-картинками. `Form.bin`
является только контейнером для сериализованного потока формы и потока модуля.
Base-backed rebuild, baseline diff, patch-worker'ы, raw/list-stream
preservation, скрытые raw object models и compatibility profiles являются
только диагностическими/исследовательскими поверхностями. Их нельзя расширять
как release path. Если XML не может собрать значение, нужно добавить
недостающее именованное понятие `OrdinaryForm` и descriptor-backed serializer,
а не патчить baseline payload. Долговечный контракт записан в
`docs/ordinary-form-target-contract.md`.

Жесткое правило публичного XML: нельзя выводить наружу сырые или индексные
платформенные данные ни под каким названием. Запрещены `ObjectModel`,
`ListStream`, `BracketStream`, `FormBin`, `LogicalStream`, `RawBracket`,
`PlatformRecords`, `Field kind="list"`, `Field kind="atom"`, base64-потоки,
binary placeholders и любые аналогичные переименованные dump/fallback/lossless
структуры. Если XML является просто переименованным сырым потоком, это
неправильная архитектура даже тогда, когда платформа его принимает.

Если низкоуровневое значение нужно для корректной обратной сборки, его нужно
поднять в именованное понятие объектной модели со схемой: контрол,
типизированное свойство конкретного контрола, типизированное событие
конкретного контрола, привязка, ссылка на картинку, описание типа или другое
публичное платформенное свойство. Serializer должен преобразовывать такой XML
во внутреннее платформенное list-stream-представление и уже затем писать
ListOutStream/Form.bin.
