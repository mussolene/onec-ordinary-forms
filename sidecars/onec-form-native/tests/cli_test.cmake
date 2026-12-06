if(NOT DEFINED OOF_CLI OR OOF_CLI STREQUAL "")
  message(FATAL_ERROR "OOF_CLI must name the oof executable")
endif()
if(NOT DEFINED TEST_ROOT OR TEST_ROOT STREQUAL "")
  message(FATAL_ERROR "TEST_ROOT must name the test's private temporary root")
endif()
set(CLI "${OOF_CLI}")
set(test_root "${TEST_ROOT}/product-cli-integration")
file(REMOVE_RECURSE "${test_root}")
file(MAKE_DIRECTORY "${test_root}/source/Form")

function(run_cli expected_result description)
  execute_process(
    COMMAND "${CLI}" ${ARGN}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
  )
  if(NOT "${result}" STREQUAL "${expected_result}")
    message(FATAL_ERROR "${description}: expected exit ${expected_result}, got ${result}\nstdout: ${stdout}\nstderr: ${stderr}")
  endif()
  if("${result}" STREQUAL "0")
    file(GLOB_RECURSE task_temporary_outputs "${test_root}/.oof-*")
    if(task_temporary_outputs)
      message(FATAL_ERROR "${description}: successful command left temporary output files: ${task_temporary_outputs}")
    endif()
  endif()
  set(CLI_STDOUT "${stdout}" PARENT_SCOPE)
endfunction()

function(require_contains value needle description)
  string(FIND "${value}" "${needle}" position)
  if(position EQUAL -1)
    message(FATAL_ERROR "${description}: expected to find '${needle}' in '${value}'")
  endif()
endfunction()

function(require_file_equals path expected description)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "${description}: missing ${path}")
  endif()
  file(READ "${path}" actual)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "${description}: contents differ\nexpected: ${expected}\nactual: ${actual}")
  endif()
endfunction()

function(require_private_mode path description)
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    execute_process(COMMAND stat -f %Lp "${path}" RESULT_VARIABLE result OUTPUT_VARIABLE mode OUTPUT_STRIP_TRAILING_WHITESPACE)
  elseif(CMAKE_HOST_UNIX)
    execute_process(COMMAND stat -c %a "${path}" RESULT_VARIABLE result OUTPUT_VARIABLE mode OUTPUT_STRIP_TRAILING_WHITESPACE)
  else()
    message(FATAL_ERROR "${description}: mode inspection is unsupported on this test host")
  endif()
  if(NOT "${result}" STREQUAL "0" OR NOT mode STREQUAL "600")
    message(FATAL_ERROR "${description}: expected mode 0600, got '${mode}' (stat result ${result})")
  endif()
endfunction()

set(source_xml "${test_root}/source/Form.xml")
set(module_file "${test_root}/source/Form/Module.bsl")
set(first_bin "${test_root}/first.bin")
set(first_xml "${test_root}/first/Form.xml")
set(second_bin "${test_root}/second.bin")
set(second_xml "${test_root}/second/Form.xml")
set(module_text "procedure RunClick()\nendprocedure\n")
file(WRITE "${source_xml}" [=[
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <Caption>Before</Caption>
  <ChildItems>
    <Button name="Run" id="2">
      <Position><Top>20</Top><Visible>false</Visible><Height>30</Height><Left>10</Left><Width>100</Width></Position>
      <Enabled>false</Enabled>
      <Caption>Run</Caption>
      <Events><Click id="3">RunClick</Click></Events>
    </Button>
  </ChildItems>
</Form>
]=])
file(WRITE "${module_file}" "${module_text}")

set(browser_dir "${test_root}/web-browser")
file(MAKE_DIRECTORY "${browser_dir}/Form")
file(WRITE "${browser_dir}/Form/Module.bsl" "")
set(browser_xml [=[
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <ChildItems>
    <ActiveXControl name="Browser" id="2">
      <Position/>
      <CLSID>8856f961-340a-11d0-a96b-00c04fd705a2</CLSID>
      <ExtentX>7938</ExtentX>
      <ExtentY>3969</ExtentY>
      <ViewMode>4</ViewMode>
      <FolderView type="WebBrowserFolderView" member="LargeIcons"/>
      <Silent>true</Silent>
      <RegisterAsDropTarget>true</RegisterAsDropTarget>
    </ActiveXControl>
  </ChildItems>
</Form>
]=])
file(WRITE "${browser_dir}/Form.xml" "${browser_xml}")
run_cli(0 "assemble named WebBrowser properties" build "${browser_dir}/Form.xml" "${browser_dir}/Form.bin")
run_cli(0 "read WebBrowser properties" dump "${browser_dir}/Form.bin" "${browser_dir}/reopened/Form.xml")
file(READ "${browser_dir}/reopened/Form.xml" browser_reopened)
foreach(property IN ITEMS "<ExtentX>7938</ExtentX>" "<ExtentY>3969</ExtentY>" "<ViewMode>4</ViewMode>"
    "member=\"LargeIcons\"" "<Silent>true</Silent>" "<RegisterAsDropTarget>true</RegisterAsDropTarget>")
  require_contains("${browser_reopened}" "${property}" "WebBrowser property round trip")
endforeach()
string(REPLACE "8856f961-340a-11d0-a96b-00c04fd705a2" "11111111-2222-4333-8444-555555555555"
  other_active_x "${browser_xml}")
file(WRITE "${browser_dir}/Form.xml" "${other_active_x}")
run_cli(1 "reject unsupported ActiveX class" build "${browser_dir}/Form.xml" "${browser_dir}/unsupported.bin" --json)
require_contains("${CLI_STDOUT}" "OOF1122" "unsupported ActiveX has a storage diagnostic")

set(morph_dir "${test_root}/activex-morph-data")
file(MAKE_DIRECTORY "${morph_dir}/Form")
file(WRITE "${morph_dir}/Form/Module.bsl" "${module_text}")
file(WRITE "${morph_dir}/Form.xml" [=[
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <Attributes>
    <Attribute id="100" name="DataInput0">
      <TypeDomain><Entry term="string" length="20"/></TypeDomain>
    </Attribute>
  </Attributes>
  <ChildItems>
    <ActiveXControl name="TextBox" id="102">
      <DataPath attributeId="100"/>
      <Position><Height>48</Height><Width>160</Width></Position>
      <CLSID>8bd21d10-ec42-11ce-9e0d-00aa006002f3</CLSID>
      <MaxLength>37</MaxLength>
      <MultiLine>true</MultiLine>
      <Locked>true</Locked>
      <AutoTab>true</AutoTab>
      <BackColor kind="absolute" red="18" green="164" blue="214"/>
      <ForeColor kind="absolute" red="123" green="33" blue="78"/>
      <Font kind="absolute" faceName="Arial Rounded MT Bold" height="14" bold="true"/>
      <PasswordChar>※</PasswordChar>
      <WordWrap>false</WordWrap>
      <SelectionMargin>false</SelectionMargin>
      <Events>
        <Change id="103">TextBoxChange</Change>
        <BeforeDragOver id="104">TextBoxBeforeDragOver</BeforeDragOver>
        <BeforeDropOrPaste id="105">TextBoxBeforeDropOrPaste</BeforeDropOrPaste>
        <DblClick id="106">TextBoxDblClick</DblClick>
        <DropButtonClick id="107">TextBoxDropButtonClick</DropButtonClick>
        <Error id="108">TextBoxError</Error>
        <KeyDown id="109">TextBoxKeyDown</KeyDown>
        <KeyPress id="110">TextBoxKeyPress</KeyPress>
        <KeyUp id="111">TextBoxKeyUp</KeyUp>
        <MouseDown id="112">TextBoxMouseDown</MouseDown>
        <MouseMove id="113">TextBoxMouseMove</MouseMove>
        <MouseUp id="114">TextBoxMouseUp</MouseUp>
        <OnChange id="115">TextBoxOnChange</OnChange>
      </Events>
    </ActiveXControl>
    <ActiveXControl name="CheckBox" id="120">
      <Position><Height>24</Height><Width>160</Width></Position>
      <CLSID>8bd21d40-ec42-11ce-9e0d-00aa006002f3</CLSID>
      <Caption>Проверено</Caption>
      <InitialValue>1</InitialValue>
      <Events>
        <DblClick id="121">CheckBoxDblClick</DblClick>
        <Click id="122">CheckBoxClick</Click>
      </Events>
    </ActiveXControl>
    <ActiveXControl name="ComboBox" id="130">
      <Position><Height>24</Height><Width>160</Width></Position>
      <CLSID>8bd21d30-ec42-11ce-9e0d-00aa006002f3</CLSID>
      <MaxLength>27</MaxLength>
      <InitialValue>Déjà</InitialValue>
      <Events>
        <DropButtonClick id="131">ComboBoxDropButtonClick</DropButtonClick>
        <KeyDown id="132">ComboBoxKeyDown</KeyDown>
        <Click id="133">ComboBoxClick</Click>
      </Events>
    </ActiveXControl>
  </ChildItems>
</Form>
]=])
run_cli(0 "assemble Forms MorphData" build "${morph_dir}/Form.xml" "${morph_dir}/Form.bin")
run_cli(0 "read Forms MorphData" dump "${morph_dir}/Form.bin" "${morph_dir}/reopened/Form.xml")
file(READ "${morph_dir}/reopened/Form.xml" text_box_reopened)
foreach(property IN ITEMS "<DataPath attributeId=\"100\"/>" "<Entry term=\"string\" length=\"20\"/>"
    "<MaxLength>37</MaxLength>" "<MultiLine>true</MultiLine>" "<Height>48</Height>" "<Width>160</Width>"
    "<Locked>true</Locked>" "<AutoTab>true</AutoTab>" "blue=\"214\"" "blue=\"78\""
    "faceName=\"Arial Rounded MT Bold\"" "<PasswordChar>※</PasswordChar>" "<WordWrap>false</WordWrap>"
    "<SelectionMargin>false</SelectionMargin>" "<Change" ">TextBoxChange</Change>")
  require_contains("${text_box_reopened}" "${property}" "Forms TextBox property round trip")
endforeach()
foreach(event IN ITEMS BeforeDragOver BeforeDropOrPaste DblClick DropButtonClick Error KeyDown
    KeyPress KeyUp MouseDown MouseMove MouseUp OnChange)
  require_contains("${text_box_reopened}" ">TextBox${event}</${event}>" "Forms TextBox event round trip")
endforeach()
foreach(property IN ITEMS "<Caption>Проверено</Caption>" "<InitialValue>1</InitialValue>"
    "<InitialValue>Déjà</InitialValue>" "<MaxLength>27</MaxLength>"
    ">CheckBoxDblClick</DblClick>" ">CheckBoxClick</Click>" ">ComboBoxDropButtonClick</DropButtonClick>"
    ">ComboBoxKeyDown</KeyDown>" ">ComboBoxClick</Click>")
  require_contains("${text_box_reopened}" "${property}" "Forms MorphData property and event round trip")
endforeach()
run_cli(0 "reassemble Forms MorphData" build "${morph_dir}/reopened/Form.xml" "${morph_dir}/second.bin")
run_cli(0 "reopen rebuilt Forms MorphData" dump "${morph_dir}/second.bin" "${morph_dir}/second/Form.xml")
require_file_equals("${morph_dir}/second/Form.xml" "${text_box_reopened}" "Forms MorphData named model round trip")
require_file_equals("${morph_dir}/second/Form/Module.bsl" "${module_text}" "Forms MorphData module round trip")

# Недоверенный пакет не должен читать модуль вне своего каталога.
set(module_escape_root "${test_root}/module-escape/Form")
file(MAKE_DIRECTORY "${module_escape_root}")
file(COPY "${source_xml}" DESTINATION "${test_root}/module-escape")
file(WRITE "${test_root}/outside-module.bsl" "OWN_OUTSIDE_MODULE_MARKER")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${module_escape_root}/Module.bsl" SYMBOLIC)
file(WRITE "${test_root}/module-escape.bin" "preserve output")
run_cli(1 "module input symlink escape" build "${test_root}/module-escape/Form.xml" "${test_root}/module-escape.bin" --json)
require_contains("${CLI_STDOUT}" "OOF0004" "module input boundary diagnostic")
require_file_equals("${test_root}/module-escape.bin" "preserve output" "module escape must not overwrite output")
file(REMOVE "${module_escape_root}/Module.bsl")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${module_escape_root}/Module.bsl")
run_cli(1 "module input hard link escape" build "${test_root}/module-escape/Form.xml" "${test_root}/module-escape.bin" --json)
require_contains("${CLI_STDOUT}" "OOF0004" "module hard link diagnostic")
require_file_equals("${test_root}/module-escape.bin" "preserve output" "module hard link must not overwrite output")
file(REMOVE "${module_escape_root}/Module.bsl")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${module_escape_root}/Module.bsl" SYMBOLIC)

# Source package -> Form.bin -> public XML and module sidecar.
run_cli(0 "initial build" build "${source_xml}" "${first_bin}" --json)
require_contains("${CLI_STDOUT}" "\"ok\":true" "initial build JSON result")

# Input files must never be used as build outputs, including aliases.
file(SHA256 "${source_xml}" source_hash)
file(SHA256 "${module_file}" module_hash)
run_cli(1 "build output is XML input" build "${source_xml}" "${source_xml}" --json)
run_cli(1 "build output is module input" build "${source_xml}" "${module_file}" --json)
file(CREATE_LINK "${source_xml}" "${test_root}/xml-input-alias" SYMBOLIC)
run_cli(1 "build output symlink aliases XML input" build "${source_xml}" "${test_root}/xml-input-alias" --json)
file(CREATE_LINK "${source_xml}" "${test_root}/xml-input-hardlink")
run_cli(1 "build output hard link aliases XML input" build "${source_xml}" "${test_root}/xml-input-hardlink" --json)
file(REMOVE "${test_root}/xml-input-alias" "${test_root}/xml-input-hardlink")
file(CREATE_LINK "${module_file}" "${test_root}/module-input-alias" SYMBOLIC)
run_cli(1 "build output symlink aliases module input" build "${source_xml}" "${test_root}/module-input-alias" --json)
file(CREATE_LINK "${module_file}" "${test_root}/module-input-hardlink")
run_cli(1 "build output hard link aliases module input" build "${source_xml}" "${test_root}/module-input-hardlink" --json)
file(REMOVE "${test_root}/module-input-alias" "${test_root}/module-input-hardlink")
file(SHA256 "${source_xml}" source_hash_after)
file(SHA256 "${module_file}" module_hash_after)
if(NOT source_hash STREQUAL source_hash_after OR NOT module_hash STREQUAL module_hash_after)
  message(FATAL_ERROR "build input collision must preserve XML and module bytes")
endif()

# The input Form.bin must not be replaced by XML or any package sidecar.
file(SHA256 "${first_bin}" first_bin_hash)
run_cli(1 "dump output is binary input" dump "${first_bin}" "${first_bin}" --json)
file(CREATE_LINK "${first_bin}" "${test_root}/dump-input-alias" SYMBOLIC)
run_cli(1 "dump output symlink aliases binary input" dump "${first_bin}" "${test_root}/dump-input-alias" --json)
file(CREATE_LINK "${first_bin}" "${test_root}/dump-input-hardlink")
run_cli(1 "dump output hard link aliases binary input" dump "${first_bin}" "${test_root}/dump-input-hardlink" --json)
file(REMOVE "${test_root}/dump-input-alias" "${test_root}/dump-input-hardlink")
file(SHA256 "${first_bin}" first_bin_hash_after)
if(NOT first_bin_hash STREQUAL first_bin_hash_after)
  message(FATAL_ERROR "dump input collision must preserve binary bytes")
endif()
set(module_collision_root "${test_root}/dump-input-module/Form")
file(MAKE_DIRECTORY "${module_collision_root}")
configure_file("${first_bin}" "${module_collision_root}/Module.bsl" COPYONLY)
file(WRITE "${test_root}/dump-input-module/Form.xml" "OLD_XML")
file(SHA256 "${module_collision_root}/Module.bsl" module_collision_hash)
run_cli(1 "dump module output is binary input" dump "${module_collision_root}/Module.bsl" "${test_root}/dump-input-module/Form.xml" --json)
file(SHA256 "${module_collision_root}/Module.bsl" module_collision_hash_after)
if(NOT module_collision_hash STREQUAL module_collision_hash_after)
  message(FATAL_ERROR "dump module collision must preserve binary bytes")
endif()
require_file_equals("${test_root}/dump-input-module/Form.xml" "OLD_XML" "dump module collision must preserve XML")
file(REMOVE "${module_collision_root}/Module.bsl")
file(CREATE_LINK "${first_bin}" "${module_collision_root}/Module.bsl" SYMBOLIC)
run_cli(1 "dump module symlink aliases binary input" dump "${first_bin}" "${test_root}/dump-input-module/Form.xml" --json)
file(REMOVE "${module_collision_root}/Module.bsl")
file(CREATE_LINK "${first_bin}" "${module_collision_root}/Module.bsl")
run_cli(1 "dump module hard link aliases binary input" dump "${first_bin}" "${test_root}/dump-input-module/Form.xml" --json)
file(REMOVE "${module_collision_root}/Module.bsl")
file(SHA256 "${first_bin}" first_bin_hash_after_aliases)
if(NOT first_bin_hash STREQUAL first_bin_hash_after_aliases)
  message(FATAL_ERROR "dump module aliases must preserve binary bytes")
endif()
require_file_equals("${test_root}/dump-input-module/Form.xml" "OLD_XML" "dump module aliases must preserve XML")

# Все производные пути проверяются до изменения XML или модуля.
file(WRITE "${test_root}/module-escape/Form.xml" "preserve XML")
run_cli(1 "module output symlink escape" dump "${first_bin}" "${test_root}/module-escape/Form.xml" --json)
require_file_equals("${test_root}/outside-module.bsl" "OWN_OUTSIDE_MODULE_MARKER" "dump must preserve outside module")
require_file_equals("${test_root}/module-escape/Form.xml" "preserve XML" "dump rejection must preserve XML")
file(REMOVE "${module_escape_root}/Module.bsl")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${module_escape_root}/Module.bsl")
run_cli(1 "module output hard link escape" dump "${first_bin}" "${test_root}/module-escape/Form.xml" --json)
require_file_equals("${test_root}/outside-module.bsl" "OWN_OUTSIDE_MODULE_MARKER" "dump must preserve hard linked module")
require_file_equals("${test_root}/module-escape/Form.xml" "preserve XML" "hard link rejection must preserve XML")
file(REMOVE "${module_escape_root}/Module.bsl")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${module_escape_root}/Module.bsl" SYMBOLIC)
file(MAKE_DIRECTORY "${test_root}/package-escape")
file(CREATE_LINK "${test_root}/module-escape/Form" "${test_root}/package-escape/Form" SYMBOLIC)
run_cli(1 "sidecar directory symlink escape" dump "${first_bin}" "${test_root}/package-escape/Form.xml" --json)
if(EXISTS "${test_root}/package-escape/Form.xml")
  message(FATAL_ERROR "dump wrote XML before rejecting the package directory symlink")
endif()
file(CREATE_LINK "${test_root}/outside-module.bsl" "${test_root}/linked-output.bin" SYMBOLIC)
run_cli(1 "binary output symlink" build "${source_xml}" "${test_root}/linked-output.bin" --json)
require_file_equals("${test_root}/outside-module.bsl" "OWN_OUTSIDE_MODULE_MARKER" "build must preserve output symlink target")
file(CREATE_LINK "${test_root}/outside-module.bsl" "${test_root}/linked-output.xml" SYMBOLIC)
run_cli(1 "XML output symlink" dump "${first_bin}" "${test_root}/linked-output.xml" --json)
require_file_equals("${test_root}/outside-module.bsl" "OWN_OUTSIDE_MODULE_MARKER" "dump must preserve XML symlink target")

run_cli(0 "initial dump" dump "${first_bin}" "${first_xml}" --json)
require_contains("${CLI_STDOUT}" "\"ok\":true" "initial dump JSON result")
require_file_equals("${test_root}/first/Form/Module.bsl" "${module_text}" "initial module preservation")

# A read-only module must reject the whole package write before replacing XML.
set(readonly_xml "${test_root}/readonly/Form.xml")
set(readonly_module "${test_root}/readonly/Form/Module.bsl")
file(MAKE_DIRECTORY "${test_root}/readonly/Form")
file(WRITE "${readonly_xml}" "OLD_XML")
file(WRITE "${readonly_module}" "OLD_MODULE")
file(CHMOD "${readonly_module}" PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
run_cli(1 "read-only module package dump" dump "${first_bin}" "${readonly_xml}" --json)
require_contains("${CLI_STDOUT}" "read-only" "read-only module write diagnostic")
require_file_equals("${readonly_xml}" "OLD_XML" "read-only module failure must preserve XML")
require_file_equals("${readonly_module}" "OLD_MODULE" "read-only module failure must preserve module")
file(CHMOD "${readonly_module}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

# Exercise rollback after XML installation using a real immutable-file refusal on macOS.
if(CMAKE_HOST_APPLE)
  find_program(CHFLAGS_COMMAND chflags REQUIRED)
  set(rollback_xml "${test_root}/rollback/Form.xml")
  set(rollback_module "${test_root}/rollback/Form/Module.bsl")
  file(MAKE_DIRECTORY "${test_root}/rollback/Form")
  file(WRITE "${rollback_xml}" "OLD_ROLLBACK_XML")
  file(WRITE "${rollback_module}" "OLD_ROLLBACK_MODULE")
  execute_process(COMMAND "${CHFLAGS_COMMAND}" uchg "${rollback_module}" RESULT_VARIABLE immutable_result)
  if(NOT immutable_result EQUAL 0)
    message(FATAL_ERROR "cannot prepare the immutable module rollback fixture")
  endif()
  execute_process(COMMAND "${CLI}" dump "${first_bin}" "${rollback_xml}" --json
    RESULT_VARIABLE rollback_result OUTPUT_VARIABLE rollback_stdout ERROR_VARIABLE rollback_stderr)
  execute_process(COMMAND "${CHFLAGS_COMMAND}" nouchg "${rollback_module}" RESULT_VARIABLE reset_result)
  if(NOT reset_result EQUAL 0)
    message(FATAL_ERROR "cannot remove the immutable flag from the own rollback fixture")
  endif()
  if(NOT rollback_result EQUAL 1)
    message(FATAL_ERROR "immutable module must reject installation: ${rollback_stdout} ${rollback_stderr}")
  endif()
  require_file_equals("${rollback_xml}" "OLD_ROLLBACK_XML" "installation failure must restore XML")
  require_file_equals("${rollback_module}" "OLD_ROLLBACK_MODULE" "installation failure must preserve module")
  file(GLOB_RECURSE rollback_temporary_files "${test_root}/rollback/.oof-*" "${test_root}/rollback/Form/.oof-*")
  if(rollback_temporary_files)
    message(FATAL_ERROR "rollback left temporary files: ${rollback_temporary_files}")
  endif()
endif()

# Replacing an existing package module preserves restrictive 0600 permissions.
set(mode_xml "${test_root}/mode-preserved/Form.xml")
set(mode_module "${test_root}/mode-preserved/Form/Module.bsl")
file(MAKE_DIRECTORY "${test_root}/mode-preserved/Form")
file(WRITE "${mode_xml}" "OLD_MODE_XML")
file(WRITE "${mode_module}" "OLD_MODE_MODULE")
file(CHMOD "${mode_xml}" PERMISSIONS OWNER_READ OWNER_WRITE)
file(CHMOD "${mode_module}" PERMISSIONS OWNER_READ OWNER_WRITE)
run_cli(0 "0600 module mode preservation" dump "${first_bin}" "${mode_xml}" --json)
require_private_mode("${mode_xml}" "dump XML permission preservation")
require_private_mode("${mode_module}" "dump module permission preservation")

# The single-file build path also rejects read-only output without truncation.
set(readonly_binary "${test_root}/readonly-output.bin")
file(WRITE "${readonly_binary}" "OLD_BINARY")
file(CHMOD "${readonly_binary}" PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
run_cli(1 "read-only binary output" build "${source_xml}" "${readonly_binary}" --json)
require_file_equals("${readonly_binary}" "OLD_BINARY" "failed single-file build must preserve output")
file(CHMOD "${readonly_binary}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

# Replacing an existing BIN also preserves its private mode.
set(mode_binary "${test_root}/mode-preserved.bin")
file(WRITE "${mode_binary}" "OLD_MODE_BINARY")
file(CHMOD "${mode_binary}" PERMISSIONS OWNER_READ OWNER_WRITE)
run_cli(0 "0600 BIN mode preservation" build "${source_xml}" "${mode_binary}" --json)
require_private_mode("${mode_binary}" "build BIN permission preservation")

# Сигнатура UTF-8 файла модуля не является символом текста BSL.
string(ASCII 239 187 191 module_bom)
file(WRITE "${module_file}" "${module_bom}${module_text}")
set(bom_bin "${test_root}/bom.bin")
set(bom_xml "${test_root}/bom/Form.xml")
run_cli(0 "UTF-8 BOM module build" build "${source_xml}" "${bom_bin}" --json)
file(READ "${first_bin}" plain_binary HEX)
file(READ "${bom_bin}" bom_binary HEX)
if(NOT plain_binary STREQUAL bom_binary)
  message(FATAL_ERROR "UTF-8 module signature changed the serialized BSL text")
endif()
run_cli(0 "UTF-8 BOM module dump" dump "${bom_bin}" "${bom_xml}" --json)
require_file_equals("${test_root}/bom/Form/Module.bsl" "${module_text}" "module signature must not become BSL text")
file(WRITE "${module_file}" "${module_text}")

# Edit a named public property, rebuild, and ensure it survives another dump.
file(READ "${first_xml}" xml_text)
string(REPLACE "<Caption>Before</Caption>" "<Caption>After</Caption>" edited_xml "${xml_text}")
string(REPLACE "<Caption>Run</Caption>" "<Caption>Launch</Caption>" edited_xml "${edited_xml}")
if(edited_xml STREQUAL xml_text)
  message(FATAL_ERROR "initial dump did not contain the expected named Caption property")
endif()
file(WRITE "${first_xml}" "${edited_xml}")
run_cli(0 "edited build" build "${first_xml}" "${second_bin}" --json)
run_cli(0 "edited dump" dump "${second_bin}" "${second_xml}" --json)
file(READ "${second_xml}" final_xml_text)
require_contains("${final_xml_text}" "<Caption>After</Caption>" "edited named Caption round-trip")
require_contains("${final_xml_text}" "<Caption>Launch</Caption>" "edited Button Caption round-trip")
require_file_equals("${test_root}/second/Form/Module.bsl" "${module_text}" "edited module preservation")

# Неполный источник не должен уничтожать данные существующего результата.
set(partial_source "${test_root}/partial/Form.xml")
set(partial_bin "${test_root}/partial.bin")
file(MAKE_DIRECTORY "${test_root}/partial/Form")
string(REPLACE "ordinaryFormVersion=\"2.1\"" "ordinaryFormVersion=\"2.1\" reconstructionComplete=\"false\""
  partial_xml "${edited_xml}")
file(WRITE "${partial_source}" "${partial_xml}")
file(WRITE "${test_root}/partial/Form/Module.bsl" "${module_text}")
file(WRITE "${partial_bin}" "preserve this output")
run_cli(1 "partial source build" build "${partial_source}" "${partial_bin}" --json)
string(JSON partial_ok GET "${CLI_STDOUT}" ok)
string(JSON partial_severity GET "${CLI_STDOUT}" diagnostics 0 severity)
if(partial_ok OR NOT partial_severity STREQUAL "error")
  message(FATAL_ERROR "partial source must fail with an error diagnostic")
endif()
require_contains("${CLI_STDOUT}" "OOF1140" "incomplete source diagnostic")
require_file_equals("${partial_bin}" "preserve this output" "partial build must not overwrite output")
file(REMOVE "${partial_bin}")
run_cli(1 "partial source new output" build "${partial_source}" "${partial_bin}" --json)
if(EXISTS "${partial_bin}")
  message(FATAL_ERROR "partial build must not create an output")
endif()

run_cli(0 "explicit draft build" build "${partial_source}" "${partial_bin}" --draft --json)
string(JSON draft_severity GET "${CLI_STDOUT}" diagnostics 0 severity)
string(JSON draft_code GET "${CLI_STDOUT}" diagnostics 0 code)
if(NOT draft_code STREQUAL "OOF1140" OR NOT draft_severity STREQUAL "warning")
  message(FATAL_ERROR "draft build must report the incomplete source")
endif()
require_file_equals("${partial_source}" "${partial_xml}" "draft build must preserve the marked XML")
run_cli(0 "draft readback" dump "${partial_bin}" "${test_root}/draft-readback/Form.xml" --json)
require_file_equals("${test_root}/draft-readback/Form.xml" "${final_xml_text}" "draft preserves the edited named model")
require_file_equals("${test_root}/draft-readback/Form/Module.bsl" "${module_text}" "draft preserves the module")

# Errors must be diagnostic, nonzero, and leave a pre-existing output untouched.
set(protected_output "${test_root}/protected.bin")
file(WRITE "${protected_output}" "preserve this output")
file(REMOVE "${module_file}")
run_cli(1 "missing Module.bsl" build "${source_xml}" "${protected_output}" --json)
require_contains("${CLI_STDOUT}" "OOF0005" "missing module diagnostic")
require_file_equals("${protected_output}" "preserve this output" "missing module must not overwrite output")

file(WRITE "${module_file}" "")
file(WRITE "${source_xml}" "<Form")
run_cli(1 "invalid XML" build "${source_xml}" "${protected_output}" --json)
require_contains("${CLI_STDOUT}" "diagnostics" "invalid XML diagnostics")
require_file_equals("${protected_output}" "preserve this output" "invalid XML must not overwrite output")

run_cli(64 "unknown validate" validate --json)
require_contains("${CLI_STDOUT}" "OOF0002" "unknown command diagnostic")
require_contains("${CLI_STDOUT}" "--coverage|dump|build" "supported command list")

# JSON diagnostics preserve valid Unicode and represent invalid bytes explicitly.
string(ASCII 1 json_control)
set(unicode_command "Ж🙂\"\\${json_control}")
run_cli(64 "Unicode and control characters in JSON" "${unicode_command}" --json)
string(JSON unicode_actual GET "${CLI_STDOUT}" diagnostics 0 actual)
if(NOT unicode_actual STREQUAL unicode_command)
  message(FATAL_ERROR "JSON must preserve valid Unicode and escaped controls")
endif()
if(UNIX)
  # Includes invalid lead, overlong, truncated, surrogate, and out-of-range sequences.
  string(ASCII 255 192 175 226 130 65 237 160 128 244 144 128 128 invalid_bytes)
  run_cli(64 "invalid UTF-8 argument in JSON" "${invalid_bytes}" --json)
  string(JSON invalid_actual GET "${CLI_STDOUT}" diagnostics 0 actual)
  set(invalid_expected "\\xFF\\xC0\\xAF\\xE2\\x82A\\xED\\xA0\\x80\\xF4\\x90\\x80\\x80")
  if(NOT invalid_actual STREQUAL invalid_expected)
    message(FATAL_ERROR "JSON must make every invalid argument byte explicit: ${invalid_actual}")
  endif()
  string(ASCII 255 invalid_path_byte)
  set(invalid_path "${test_root}/missing-${invalid_path_byte}.xml")
  run_cli(1 "invalid UTF-8 filesystem path in JSON" build "${invalid_path}" "${test_root}/invalid-path.bin" --json)
  string(JSON invalid_path_message GET "${CLI_STDOUT}" diagnostics 0 message)
  require_contains("${invalid_path_message}" "\\xFF" "invalid filesystem byte in JSON diagnostic")
endif()

run_cli(64 "wrong arity" build only-one-operand --json)
require_contains("${CLI_STDOUT}" "OOF0003" "wrong arity diagnostic")
run_cli(0 "coverage JSON report" --coverage --json)
string(JSON coverage_ok GET "${CLI_STDOUT}" ok)
string(JSON coverage_version GET "${CLI_STDOUT}" targetPlatformVersion)
string(JSON catalog_controls GET "${CLI_STDOUT}" catalogControlCount)
string(JSON target_controls GET "${CLI_STDOUT}" targetControlCount)
string(JSON excluded_count LENGTH "${CLI_STDOUT}" excludedControls)
string(JSON excluded_control GET "${CLI_STDOUT}" excludedControls 0)
string(JSON catalog_properties GET "${CLI_STDOUT}" catalogControlPropertyOccurrences)
string(JSON excluded_properties GET "${CLI_STDOUT}" excludedControlPropertyOccurrences)
string(JSON descriptor_complete GET "${CLI_STDOUT}" descriptorCoverageComplete)
string(JSON remaining_properties GET "${CLI_STDOUT}" remaining properties)
string(JSON remaining_events GET "${CLI_STDOUT}" remaining events)
string(JSON remaining_defaults GET "${CLI_STDOUT}" remaining unknownDefaults)
string(JSON remaining_storage GET "${CLI_STDOUT}" remaining missingStorageCodecs)
string(JSON remaining_value_kinds GET "${CLI_STDOUT}" remaining unknownValueKinds)
string(JSON remaining_value_codecs GET "${CLI_STDOUT}" remaining unclassifiedValueCodecs)
math(EXPR remaining_total "${remaining_properties}+${remaining_events}+${remaining_defaults}+${remaining_storage}+${remaining_value_kinds}+${remaining_value_codecs}")
if(NOT coverage_ok OR NOT coverage_version STREQUAL "8.5.1.1343" OR
   NOT catalog_controls EQUAL 26 OR NOT target_controls EQUAL 25 OR
   NOT excluded_count EQUAL 1 OR NOT excluded_control STREQUAL "ActiveXControl" OR
   NOT catalog_properties EQUAL 624 OR NOT excluded_properties EQUAL 29 OR
   NOT descriptor_complete STREQUAL "OFF" OR remaining_total LESS 1)
  message(FATAL_ERROR "coverage JSON has unexpected values: ${CLI_STDOUT}")
endif()
run_cli(0 "coverage text report" --coverage)
require_contains("${CLI_STDOUT}" "25/26 controls" "coverage text target scope")
require_contains("${CLI_STDOUT}" "ActiveXControl excluded" "coverage text exclusions")
require_contains("${CLI_STDOUT}" "Remaining classifications" "coverage text remaining work")
run_cli(0 "help" --help)
require_contains("${CLI_STDOUT}" "oof dump" "help dump command")
require_contains("${CLI_STDOUT}" "oof build" "help build command")
require_contains("${CLI_STDOUT}" "oof --coverage" "help coverage command")
require_contains("${CLI_STDOUT}" "Module.bsl" "help module requirement")
foreach(removed_command validate diff edit)
  string(FIND "${CLI_STDOUT}" "${removed_command}" command_position)
  if(NOT command_position EQUAL -1)
    message(FATAL_ERROR "help must not advertise removed command ${removed_command}")
  endif()
endforeach()

# An intentionally empty module is still an explicit, valid sidecar.
set(empty_module_source "${test_root}/empty/Form.xml")
set(empty_module_bin "${test_root}/empty.bin")
file(MAKE_DIRECTORY "${test_root}/empty/Form")
file(WRITE "${empty_module_source}" [=[
<Form id="1" name="Main" ordinaryFormVersion="2.1"><Caption>Empty</Caption></Form>
]=])
file(WRITE "${test_root}/empty/Form/Module.bsl" "")
run_cli(0 "empty Module.bsl" build "${empty_module_source}" "${empty_module_bin}")

# Named Button.Picture resolves to bytes under the Form package and dumps them back out.
set(picture_source "${test_root}/picture/Form.xml")
set(picture_root "${test_root}/picture/Form")
set(picture_path "${picture_root}/Items/Logo/Picture.bmp")
file(MAKE_DIRECTORY "${picture_root}/Items/Logo")
file(WRITE "${picture_root}/Module.bsl" "")
file(WRITE "${picture_path}" "BM-test-picture-bytes")
file(WRITE "${picture_source}" [=[
<Form id="1" name="PictureForm" ordinaryFormVersion="2.1">
  <PictureAssets><PictureAsset id="42" relativePath="Items/Logo/Picture.bmp" format="bmp" transparent="true"/></PictureAssets>
  <ChildItems><Button id="2" name="Logo"><Position/><Picture>42</Picture></Button></ChildItems>
</Form>
]=])
set(picture_bin "${test_root}/picture.bin")
set(picture_dump "${test_root}/picture-dump/Form.xml")
run_cli(0 "Button.Picture build" build "${picture_source}" "${picture_bin}" --json)

# A build cannot overwrite the picture bytes it has just read.
file(SHA256 "${picture_path}" picture_input_hash)
run_cli(1 "build output is picture input" build "${picture_source}" "${picture_path}" --json)
file(CREATE_LINK "${picture_path}" "${test_root}/picture-input-alias" SYMBOLIC)
run_cli(1 "build output symlink aliases picture input" build "${picture_source}" "${test_root}/picture-input-alias" --json)
file(CREATE_LINK "${picture_path}" "${test_root}/picture-input-hardlink")
run_cli(1 "build output hard link aliases picture input" build "${picture_source}" "${test_root}/picture-input-hardlink" --json)
file(REMOVE "${test_root}/picture-input-alias" "${test_root}/picture-input-hardlink")
file(SHA256 "${picture_path}" picture_input_hash_after)
if(NOT picture_input_hash STREQUAL picture_input_hash_after)
  message(FATAL_ERROR "build picture collision must preserve picture bytes")
endif()

# A picture sidecar destination must not replace the binary being dumped.
set(picture_collision_root "${test_root}/dump-input-picture/Form")
set(picture_collision_input "${picture_collision_root}/Items/Logo/Picture.bmp")
file(MAKE_DIRECTORY "${picture_collision_root}/Items/Logo")
configure_file("${picture_bin}" "${picture_collision_input}" COPYONLY)
file(WRITE "${test_root}/dump-input-picture/Form.xml" "OLD_XML")
file(SHA256 "${picture_collision_input}" picture_collision_hash)
run_cli(1 "dump picture output is binary input" dump "${picture_collision_input}" "${test_root}/dump-input-picture/Form.xml" --json)
file(SHA256 "${picture_collision_input}" picture_collision_hash_after)
if(NOT picture_collision_hash STREQUAL picture_collision_hash_after)
  message(FATAL_ERROR "dump picture collision must preserve binary bytes")
endif()
require_file_equals("${test_root}/dump-input-picture/Form.xml" "OLD_XML" "dump picture collision must preserve XML")
file(SHA256 "${picture_bin}" picture_bin_hash)
file(REMOVE "${picture_collision_input}")
file(CREATE_LINK "${picture_bin}" "${picture_collision_input}" SYMBOLIC)
run_cli(1 "dump picture symlink aliases binary input" dump "${picture_bin}" "${test_root}/dump-input-picture/Form.xml" --json)
file(REMOVE "${picture_collision_input}")
file(CREATE_LINK "${picture_bin}" "${picture_collision_input}")
run_cli(1 "dump picture hard link aliases binary input" dump "${picture_bin}" "${test_root}/dump-input-picture/Form.xml" --json)
file(REMOVE "${picture_collision_input}")
file(SHA256 "${picture_bin}" picture_bin_hash_after)
if(NOT picture_bin_hash STREQUAL picture_bin_hash_after)
  message(FATAL_ERROR "dump picture aliases must preserve binary bytes")
endif()
require_file_equals("${test_root}/dump-input-picture/Form.xml" "OLD_XML" "dump picture aliases must preserve XML")

run_cli(0 "Button.Picture dump" dump "${picture_bin}" "${picture_dump}" --json)
# A picture output conflict is preflighted before XML or module installation.
set(picture_conflict_xml "${test_root}/picture-conflict/Form.xml")
set(picture_conflict_module "${test_root}/picture-conflict/Form/Module.bsl")
set(picture_conflict_asset "${test_root}/picture-conflict/Form/Items/Logo/Picture.bmp")
file(MAKE_DIRECTORY "${picture_conflict_asset}")
file(WRITE "${picture_conflict_xml}" "OLD_PICTURE_XML")
file(WRITE "${picture_conflict_module}" "OLD_PICTURE_MODULE")
run_cli(1 "picture output directory conflict" dump "${picture_bin}" "${picture_conflict_xml}" --json)
require_file_equals("${picture_conflict_xml}" "OLD_PICTURE_XML" "picture output error must preserve XML")
require_file_equals("${picture_conflict_module}" "OLD_PICTURE_MODULE" "picture output error must preserve module")
if(NOT IS_DIRECTORY "${picture_conflict_asset}")
  message(FATAL_ERROR "picture output conflict directory was replaced")
endif()


require_file_equals("${test_root}/picture-dump/Form/Items/Logo/Picture.bmp" "BM-test-picture-bytes"
  "picture bytes must be written to the external package")
file(READ "${picture_dump}" picture_xml)
require_contains("${picture_xml}" "relativePath=\"Items/Logo/Picture.bmp\"" "dumped asset path")
require_contains("${picture_xml}" "format=\"bmp\"" "dumped asset format")
require_contains("${picture_xml}" "transparent=\"true\"" "dumped asset transparency")
set(picture_rebuild "${test_root}/picture-rebuilt.bin")
run_cli(0 "Button.Picture rebuilt dump" build "${picture_dump}" "${picture_rebuild}" --json)
run_cli(0 "Button.Picture rebuilt load" dump "${picture_rebuild}" "${test_root}/picture-rebuilt/Form.xml" --json)
require_file_equals("${test_root}/picture-rebuilt/Form/Items/Logo/Picture.bmp" "BM-test-picture-bytes"
  "picture bytes must survive dump and rebuild")

set(draft_picture "${test_root}/draft-picture")
file(MAKE_DIRECTORY "${draft_picture}/Form/Panel")
string(ASCII 255 216 255 217 draft_jpeg)
file(WRITE "${draft_picture}/Form/Panel/Picture.jpg" "${draft_jpeg}")
file(WRITE "${draft_picture}/Form/Module.bsl" "${module_text}")
file(WRITE "${draft_picture}/Form.xml" [=[
<Form id="1" name="DraftPicture" ordinaryFormVersion="2.1" reconstructionComplete="false">
  <CaptionPicture>42</CaptionPicture><Panel><Picture>42</Picture></Panel>
  <Events><OnOpen id="5">OpenForm</OnOpen></Events>
  <PictureAssets><PictureAsset id="42" relativePath="Panel/Picture.jpg" format="jpeg"
    transparent="true" transparentX="1" transparentY="2"/></PictureAssets>
</Form>
]=])
run_cli(0 "draft build compares shared picture contents by owner" build "${draft_picture}/Form.xml"
  "${draft_picture}/Form.bin" --draft --json)
require_contains("${CLI_STDOUT}" "OOF1140" "draft picture build retains incomplete source warning")
run_cli(0 "dump rebuilt draft with shared picture" dump "${draft_picture}/Form.bin" "${draft_picture}/Restored.xml")
require_file_equals("${draft_picture}/Restored/CaptionPicture.jpeg" "${draft_jpeg}" "caption picture retains the shared bytes")
require_file_equals("${draft_picture}/Restored/Panel/Picture.jpeg" "${draft_jpeg}" "panel picture retains the shared bytes")
require_file_equals("${draft_picture}/Restored/Module.bsl" "${module_text}" "draft picture build preserves the module")

set(outside_picture_dir "${test_root}/outside-picture-dir")
file(MAKE_DIRECTORY "${outside_picture_dir}")
set(directory_escape_root "${test_root}/directory-escape/Form")
file(MAKE_DIRECTORY "${directory_escape_root}")
file(CREATE_LINK "${outside_picture_dir}" "${directory_escape_root}/Items" SYMBOLIC)
run_cli(1 "picture dump directory symlink escape" dump "${picture_bin}" "${test_root}/directory-escape/Form.xml" --json)
require_contains("${CLI_STDOUT}" "OOF0004" "picture dump directory symlink diagnostic")
if(EXISTS "${outside_picture_dir}/Logo")
  message(FATAL_ERROR "picture dump created an outside directory before rejecting symlink escape")
endif()

set(outside_picture_file "${test_root}/outside-picture.bmp")
file(WRITE "${outside_picture_file}" "BM-preserve")
set(file_escape_root "${test_root}/file-escape/Form")
file(MAKE_DIRECTORY "${file_escape_root}/Items/Logo")
file(CREATE_LINK "${outside_picture_file}" "${file_escape_root}/Items/Logo/Picture.bmp" SYMBOLIC)
run_cli(1 "picture dump file symlink escape" dump "${picture_bin}" "${test_root}/file-escape/Form.xml" --json)
require_contains("${CLI_STDOUT}" "OOF0004" "picture dump file symlink diagnostic")
require_file_equals("${outside_picture_file}" "BM-preserve" "picture dump must not follow an output file symlink")

file(REMOVE "${picture_path}")
run_cli(1 "missing picture file" build "${picture_source}" "${test_root}/picture-missing.bin" --json)
require_contains("${CLI_STDOUT}" "OOF0006" "missing picture file diagnostic")
file(WRITE "${test_root}/outside.bmp" "BM-outside")
file(CREATE_LINK "${test_root}/outside.bmp" "${picture_path}" SYMBOLIC)
run_cli(1 "picture symlink escape" build "${picture_source}" "${test_root}/picture-escape.bin" --json)
require_contains("${CLI_STDOUT}" "OOF0006" "picture symlink escape diagnostic")

# Отказ по размеру происходит до чтения содержимого и изменения результата.
set(oversized_input "${test_root}/oversized-input")
string(REPEAT "x" 1048576 input_chunk)
file(WRITE "${oversized_input}" "")
foreach(chunk RANGE 1 64)
  file(APPEND "${oversized_input}" "${input_chunk}")
endforeach()
unset(input_chunk)
file(APPEND "${oversized_input}" "x")
foreach(command dump build)
  run_cli(1 "oversized ${command} input" "${command}" "${oversized_input}" "${protected_output}" --json)
  require_contains("${CLI_STDOUT}" "64 MiB" "input size limit diagnostic")
  require_file_equals("${protected_output}" "preserve this output" "oversized input must preserve output")
endforeach()
file(RENAME "${oversized_input}" "${test_root}/empty/Form/Module.bsl")
run_cli(1 "oversized module input" build "${empty_module_source}" "${protected_output}" --json)
require_contains("${CLI_STDOUT}" "64 MiB" "module size limit diagnostic")
require_file_equals("${protected_output}" "preserve this output" "oversized module must preserve output")
file(REMOVE "${test_root}/empty/Form/Module.bsl")

# Два допустимых по отдельности файла также ограничены общим бюджетом.
file(REMOVE "${picture_path}")
set(second_picture "${picture_root}/Items/Second/Picture.bmp")
file(MAKE_DIRECTORY "${picture_root}/Items/Second")
file(WRITE "${picture_path}" "BM")
file(WRITE "${second_picture}" "BM")
string(REPEAT "x" 1048576 input_chunk)
foreach(chunk RANGE 1 32)
  file(APPEND "${picture_path}" "${input_chunk}")
  file(APPEND "${second_picture}" "${input_chunk}")
endforeach()
unset(input_chunk)
file(WRITE "${picture_source}" [=[
<Form id="1" name="PictureBudget" ordinaryFormVersion="2.1">
  <PictureAssets>
    <PictureAsset id="42" relativePath="Items/Logo/Picture.bmp" format="bmp"/>
    <PictureAsset id="43" relativePath="Items/Second/Picture.bmp" format="bmp"/>
  </PictureAssets>
  <ChildItems>
    <Button id="2" name="Logo"><Position/><Picture>42</Picture></Button>
    <Button id="3" name="Second"><Position/><Picture>43</Picture></Button>
  </ChildItems>
</Form>
]=])
run_cli(1 "aggregate picture limit" build "${picture_source}" "${protected_output}" --json)
require_contains("${CLI_STDOUT}" "OOF0006" "picture budget diagnostic")
require_contains("${CLI_STDOUT}" "remaining picture package limit" "aggregate size diagnostic")
require_file_equals("${protected_output}" "preserve this output" "picture budget must preserve output")
file(REMOVE "${picture_path}" "${second_picture}")

# Типизированная ссылка собирается самостоятельно; внешний индекс необязателен.
set(metadata_root "${test_root}/metadata")
file(MAKE_DIRECTORY "${metadata_root}/Catalogs" "${test_root}/metadata-source/Form")
set(metadata_catalog [=[<MetaDataObject xmlns="http://v8.1c.ru/8.3/MDClasses" xmlns:xr="http://v8.1c.ru/8.3/xcf/readable" xmlns:v8="http://v8.1c.ru/8.1/data/core" xmlns:xs="http://www.w3.org/2001/XMLSchema"><Catalog uuid="22222222-2222-2222-2222-222222222222"><InternalInfo><xr:GeneratedType name="CatalogObject.Test" category="Object"><xr:TypeId>11111111-1111-1111-1111-111111111111</xr:TypeId></xr:GeneratedType></InternalInfo><Properties><Name>Test</Name></Properties><ChildObjects><Attribute uuid="33333333-3333-3333-3333-333333333333"><Properties><Name>Text</Name><Type><v8:Type>xs:string</v8:Type><v8:StringQualifiers><v8:Length>20</v8:Length><v8:AllowedLength>Variable</v8:AllowedLength></v8:StringQualifiers></Type></Properties></Attribute></ChildObjects></Catalog></MetaDataObject>]=])
file(WRITE "${metadata_root}/Catalogs/Test.xml" "${metadata_catalog}")
file(WRITE "${test_root}/metadata-source/Form.xml" [=[<Form id="1" name="Form" ordinaryFormVersion="2.1"><Attributes><Attribute id="0" name="Source"><TypeDomain><Entry term="object" typeUuid="11111111-1111-1111-1111-111111111111"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="2" name="Text"><DataPath attributeId="0"><Member name="Text" uuid="33333333-3333-3333-3333-333333333333"><TypeDomain><Entry term="string" length="20"/></TypeDomain></Member></DataPath><Position/></InputField></ChildItems></Form>]=])
file(WRITE "${test_root}/metadata-source/Form/Module.bsl" "")
run_cli(0 "independent metadata member build" build "${test_root}/metadata-source/Form.xml" "${test_root}/metadata.bin" --json)
run_cli(0 "metadata member dump" dump "${test_root}/metadata.bin" "${test_root}/metadata-dump/Form.xml" --metadata "${metadata_root}" --json)
file(READ "${test_root}/metadata-dump/Form.xml" metadata_xml)
require_contains("${metadata_xml}" "name=\"Text\"" "named metadata path")
run_cli(0 "independent metadata member dump" dump "${test_root}/metadata.bin" "${test_root}/metadata-independent/Form.xml" --json)
file(READ "${test_root}/metadata-independent/Form.xml" independent_xml)
require_contains("${independent_xml}" "33333333-3333-3333-3333-333333333333" "independent member identity")

# The form's surrounding export contains the metadata of a different object.
set(metadata_form_dir "CommonForms/Demo/Ext")
file(WRITE "${metadata_root}/Configuration.xml" [=[<MetaDataObject xmlns="http://v8.1c.ru/8.3/MDClasses"><Configuration uuid="44444444-4444-4444-4444-444444444444"><Properties><Name>Demo</Name></Properties><ChildObjects><Catalog>Test</Catalog><CommonForm>Demo</CommonForm></ChildObjects></Configuration></MetaDataObject>]=])
file(MAKE_DIRECTORY "${metadata_root}/${metadata_form_dir}")
file(WRITE "${metadata_root}/CommonForms/Demo.xml" [=[<MetaDataObject xmlns="http://v8.1c.ru/8.3/MDClasses"><CommonForm uuid="55555555-5555-5555-5555-555555555555"><Properties><Name>Demo</Name></Properties></CommonForm></MetaDataObject>]=])
configure_file("${test_root}/metadata.bin" "${metadata_root}/${metadata_form_dir}/Form.bin" COPYONLY)
run_cli(0 "ordinary form finds the containing configuration" dump "${metadata_root}/${metadata_form_dir}/Form.bin"
  "${test_root}/metadata-auto/Form.xml" --json)
require_file_equals("${test_root}/metadata-auto/Form.xml" "${metadata_xml}" "automatic catalog metadata")

set(metadata_tree_xml "${test_root}/metadata-tree-xml")
set(metadata_tree_bin "${test_root}/metadata-tree-bin")
run_cli(0 "directory dump finds its configuration" dump "${metadata_root}" "${metadata_tree_xml}" --json)
require_file_equals("${metadata_tree_xml}/${metadata_form_dir}/Form.xml" "${metadata_xml}" "directory metadata read")
string(REPLACE " uuid=\"33333333-3333-3333-3333-333333333333\"" "" metadata_named_only "${metadata_xml}")
file(WRITE "${metadata_tree_xml}/${metadata_form_dir}/Form.xml" "${metadata_named_only}")
run_cli(1 "single form build recognizes a configured member without its UUID" build
  "${metadata_tree_xml}/${metadata_form_dir}/Form.xml" "${test_root}/metadata-auto.bin" --json)
require_contains("${CLI_STDOUT}" "A configured member requires its UUID in the form" "automatic build metadata validation")
file(WRITE "${metadata_tree_xml}/${metadata_form_dir}/Form.xml" "${metadata_xml}")
run_cli(0 "single form build finds its configuration" build
  "${metadata_tree_xml}/${metadata_form_dir}/Form.xml" "${test_root}/metadata-auto.bin" --json)
run_cli(0 "directory build finds its configuration" build "${metadata_tree_xml}" "${metadata_tree_bin}" --json)
run_cli(0 "read the automatically rebuilt binary" dump "${metadata_tree_bin}/${metadata_form_dir}/Form.bin"
  "${test_root}/metadata-auto-readback/Form.xml" --metadata "${metadata_root}" --json)
require_file_equals("${test_root}/metadata-auto-readback/Form.xml" "${metadata_xml}" "directory metadata round-trip")

set(metadata_override "${test_root}/metadata-override")
file(MAKE_DIRECTORY "${metadata_override}/Catalogs")
string(REPLACE "<Name>Text</Name>" "<Name>Renamed</Name>" metadata_other_names "${metadata_catalog}")
file(WRITE "${metadata_override}/Catalogs/Test.xml" "${metadata_other_names}")
run_cli(0 "explicit metadata overrides the containing configuration" dump "${metadata_root}/${metadata_form_dir}/Form.bin"
  "${test_root}/metadata-explicit/Form.xml" --metadata "${metadata_override}" --json)
file(READ "${test_root}/metadata-explicit/Form.xml" metadata_explicit_xml)
require_contains("${metadata_explicit_xml}" "name=\"Renamed\"" "explicit metadata name")

run_cli(1 "metadata input cannot be overwritten" dump "${test_root}/metadata.bin" "${metadata_root}/Catalogs/Test.xml" --metadata "${metadata_root}" --json)
require_file_equals("${metadata_root}/Catalogs/Test.xml" "${metadata_catalog}" "metadata input overwrite protection")
file(CREATE_LINK "${metadata_root}/Catalogs/Test.xml" "${metadata_root}/Catalogs/Link.xml" SYMBOLIC)
run_cli(1 "metadata symlink forbidden" build "${test_root}/metadata-source/Form.xml" "${protected_output}" --metadata "${metadata_root}" --json)
require_file_equals("${protected_output}" "preserve this output" "metadata symlink preserves output")
file(REMOVE "${metadata_root}/Catalogs/Link.xml")
run_cli(1 "metadata option requires argument" build "${source_xml}" "${protected_output}" --metadata --json)

# Прикладные имена типов подключаются отдельной схемой, без дерева конфигурации.
set(type_schema "${test_root}/configuration-types.xsd")
set(type_schema_text [=[<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="http://v8.1c.ru/8.1/data/enterprise/current-config"><xs:complexType name="CatalogObject.Test"><xs:annotation><xs:appinfo><TypeIdentity xmlns="urn:oof:configuration-types:1" uuid="11111111-1111-1111-1111-111111111111"/></xs:appinfo></xs:annotation><xs:sequence/></xs:complexType></xs:schema>]=])
file(WRITE "${type_schema}" "${type_schema_text}")
run_cli(0 "dynamic configured type dump" dump "${test_root}/metadata.bin" "${test_root}/typed-dump/Form.xml" --type-schema "${type_schema}" --json)
file(READ "${test_root}/typed-dump/Form.xml" typed_xml)
require_contains("${typed_xml}" "typeName=\"CatalogObject.Test\"" "configured type name supplied by GUID")
require_contains("${typed_xml}" "<Member uuid=\"33333333-3333-3333-3333-333333333333\"" "member identity must not be confused with type identity")
run_cli(0 "dynamic configured type build" build "${test_root}/typed-dump/Form.xml" "${test_root}/typed-rebuilt.bin" --type-schema "${type_schema}" --json)
run_cli(1 "type schema input overwrite" dump "${test_root}/metadata.bin" "${type_schema}" --type-schema "${type_schema}" --json)
require_file_equals("${type_schema}" "${type_schema_text}" "type schema source must not be overwritten")
file(MAKE_DIRECTORY "${test_root}/schema-module-alias/Form")
file(WRITE "${test_root}/schema-module-alias/Form/Module.bsl" "${type_schema_text}")
run_cli(1 "type schema module alias protection" dump "${test_root}/metadata.bin" "${test_root}/schema-module-alias/Form.xml" --type-schema "${test_root}/schema-module-alias/Form/Module.bsl" --json)
require_file_equals("${test_root}/schema-module-alias/Form/Module.bsl" "${type_schema_text}" "dump must preserve aliased type schema input")
run_cli(1 "type schema missing option argument" dump "${first_bin}" "${protected_output}" --type-schema --json)
run_cli(1 "duplicate type schema option" dump "${first_bin}" "${protected_output}" --type-schema "${type_schema}" --type-schema "${type_schema}" --json)
set(declarations_schema "${test_root}/unannotated-types.xsd")
file(WRITE "${declarations_schema}" [=[<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="http://v8.1c.ru/8.1/data/enterprise/current-config"><xs:complexType name="CatalogObject.Test"/></xs:schema>]=])
run_cli(0 "declarations without GUID map" dump "${test_root}/metadata.bin" "${test_root}/unannotated-dump/Form.xml" --type-schema "${declarations_schema}" --json)
require_contains("${CLI_STDOUT}" "OOF1143" "missing GUID annotations must be reported explicitly")
file(WRITE "${test_root}/unsafe-types.xsd" [=[<!DOCTYPE schema [<!ENTITY hidden SYSTEM "must-not-load">]><xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="http://v8.1c.ru/8.1/data/enterprise/current-config"/>]=])
run_cli(1 "type schema DTD rejected" dump "${first_bin}" "${protected_output}" --type-schema "${test_root}/unsafe-types.xsd" --json)
require_file_equals("${protected_output}" "preserve this output" "invalid type schema must preserve output")

# Дерево выгрузки может содержать обычные и управляемые формы одновременно.
function(require_tree_result command expected_output)
  string(JSON tree_ok GET "${CLI_STDOUT}" ok)
  string(JSON tree_command GET "${CLI_STDOUT}" command)
  string(JSON tree_output GET "${CLI_STDOUT}" output)
  string(JSON tree_count GET "${CLI_STDOUT}" convertedForms)
  if(NOT tree_ok OR NOT tree_command STREQUAL command OR NOT tree_output STREQUAL expected_output OR NOT tree_count EQUAL 2)
    message(FATAL_ERROR "directory ${command} returned an unexpected result: ${CLI_STDOUT}")
  endif()
endfunction()

set(tree_case "${test_root}/tree")
set(tree_bin "${tree_case}/binary")
set(tree_xml "${tree_case}/xml")
set(tree_rebuilt "${tree_case}/rebuilt")
set(tree_roundtrip "${tree_case}/roundtrip")
set(tree_plain "Documents/Demo/Forms/Alpha/Ext")
set(tree_picture "CommonForms/Picture/Ext")
set(tree_managed "CommonForms/Managed/Ext")
set(tree_asset "${tree_picture}/Form/Items/Logo/Picture.bmp")
set(tree_unrelated "${tree_picture}/Form/Items/Logo/Notes.txt")
file(MAKE_DIRECTORY "${tree_bin}/${tree_plain}" "${tree_bin}/${tree_picture}/Form/Items/Logo" "${tree_bin}/${tree_managed}/Form")
configure_file("${first_bin}" "${tree_bin}/${tree_plain}/Form.bin" COPYONLY)
configure_file("${picture_bin}" "${tree_bin}/${tree_picture}/Form.bin" COPYONLY)
set(managed_form [=[<Form xmlns="http://v8.1c.ru/8.3/xcf/logform" version="2.20">
  <!-- ordinaryFormVersion="2.1" inside a comment does not mark the root. -->
</Form>
]=])
set(managed_module "// Managed form module\n")
set(tree_metadata "<MetaDataObject/>\n")
file(WRITE "${tree_bin}/${tree_managed}/Form.xml" "${managed_form}")
file(WRITE "${tree_bin}/${tree_managed}/Form/Module.bsl" "${managed_module}")
file(WRITE "${tree_bin}/Documents/Demo/Forms/Alpha.xml" "${tree_metadata}")
file(WRITE "${tree_bin}/${tree_unrelated}" "unrelated file in the form package")
file(WRITE "${tree_bin}/.git/config" "synthetic Git metadata")

run_cli(0 "dump mixed form tree" dump "${tree_bin}" "${tree_xml}" --json)
require_tree_result(dump "${tree_xml}")
if(EXISTS "${tree_xml}/${tree_plain}/Form.bin" OR EXISTS "${tree_xml}/${tree_picture}/Form.bin" OR EXISTS "${tree_xml}/.git")
  message(FATAL_ERROR "directory dump retained a converted binary or Git metadata")
endif()
require_file_equals("${tree_xml}/${tree_plain}/Form/Module.bsl" "${module_text}" "dumped ordinary module")
require_file_equals("${tree_xml}/${tree_asset}" "BM-test-picture-bytes" "dumped ordinary picture")
file(READ "${tree_xml}/${tree_plain}/Form.xml" tree_plain_xml)
require_contains("${tree_plain_xml}" "<Caption>Before</Caption>" "dumped ordinary Caption")
string(REPLACE "<Caption>Before</Caption>" "<Caption>Tree edit</Caption>" tree_edited_xml "${tree_plain_xml}")
file(WRITE "${tree_xml}/${tree_plain}/Form.xml" "${tree_edited_xml}")

run_cli(0 "build edited mixed form tree" build "${tree_xml}" "${tree_rebuilt}" --json)
require_tree_result(build "${tree_rebuilt}")
foreach(form_ext IN ITEMS "${tree_plain}" "${tree_picture}")
  if(NOT EXISTS "${tree_rebuilt}/${form_ext}/Form.bin" OR EXISTS "${tree_rebuilt}/${form_ext}/Form.xml" OR EXISTS "${tree_rebuilt}/${form_ext}/Form/Module.bsl")
    message(FATAL_ERROR "directory build did not replace the ordinary XML and module at ${form_ext}")
  endif()
endforeach()
if(EXISTS "${tree_rebuilt}/${tree_asset}")
  message(FATAL_ERROR "directory build retained the referenced ordinary picture sidecar")
endif()
require_file_equals("${tree_xml}/${tree_asset}" "BM-test-picture-bytes" "build preserved its picture input")
require_file_equals("${tree_xml}/${tree_plain}/Form.xml" "${tree_edited_xml}" "build preserved its edited XML input")
file(SHA256 "${tree_bin}/${tree_plain}/Form.bin" tree_input_bin_hash)
file(SHA256 "${tree_bin}/${tree_picture}/Form.bin" tree_input_picture_hash)
if(NOT tree_input_bin_hash STREQUAL first_bin_hash OR NOT tree_input_picture_hash STREQUAL picture_bin_hash)
  message(FATAL_ERROR "directory operations changed their binary inputs")
endif()

run_cli(0 "dump rebuilt mixed form tree" dump "${tree_rebuilt}" "${tree_roundtrip}" --json)
require_tree_result(dump "${tree_roundtrip}")
file(READ "${tree_roundtrip}/${tree_plain}/Form.xml" tree_roundtrip_xml)
require_contains("${tree_roundtrip_xml}" "<Caption>Tree edit</Caption>" "directory round-trip retained the XML edit")
require_file_equals("${tree_roundtrip}/${tree_plain}/Form/Module.bsl" "${module_text}" "directory round-trip ordinary module")
require_file_equals("${tree_roundtrip}/${tree_asset}" "BM-test-picture-bytes" "directory round-trip ordinary picture")
foreach(tree IN ITEMS "${tree_xml}" "${tree_rebuilt}" "${tree_roundtrip}")
  require_file_equals("${tree}/${tree_managed}/Form.xml" "${managed_form}" "managed XML bytes")
  require_file_equals("${tree}/${tree_managed}/Form/Module.bsl" "${managed_module}" "managed BSL bytes")
  require_file_equals("${tree}/Documents/Demo/Forms/Alpha.xml" "${tree_metadata}" "form metadata bytes")
  require_file_equals("${tree}/${tree_unrelated}" "unrelated file in the form package" "unrelated sidecar bytes")
endforeach()

# Отказ при последующей форме не публикует результирующее дерево или временные файлы.
set(tree_bad "${tree_case}/bad")
set(tree_bad_output "${tree_case}/rejected")
file(MAKE_DIRECTORY "${tree_bad}/CommonForms/Alpha/Ext/Form" "${tree_bad}/CommonForms/ZBroken/Ext")
configure_file("${tree_xml}/${tree_plain}/Form.xml" "${tree_bad}/CommonForms/Alpha/Ext/Form.xml" COPYONLY)
configure_file("${tree_xml}/${tree_plain}/Form/Module.bsl" "${tree_bad}/CommonForms/Alpha/Ext/Form/Module.bsl" COPYONLY)
configure_file("${tree_xml}/${tree_plain}/Form.xml" "${tree_bad}/CommonForms/ZBroken/Ext/Form.xml" COPYONLY)
file(GLOB tree_entries_before "${tree_case}/*" "${tree_case}/.*")
run_cli(1 "directory build missing module in second form" build "${tree_bad}" "${tree_bad_output}" --json)
require_contains("${CLI_STDOUT}" "OOF0005" "directory failure preserved the missing module diagnostic")
require_contains("${CLI_STDOUT}" "CommonForms/ZBroken/Ext/Form" "directory failure identifies the failing form")
file(GLOB tree_entries_after "${tree_case}/*" "${tree_case}/.*")
if(EXISTS "${tree_bad_output}" OR NOT tree_entries_before STREQUAL tree_entries_after)
  message(FATAL_ERROR "directory build failure left output or staging files: ${tree_entries_after}")
endif()
file(WRITE "${tree_bad}/CommonForms/ZBroken/Ext/Form/Module.bsl" "")
file(WRITE "${tree_bad}/CommonForms/ZBroken/Ext/Form.xml"
  [=[<Form id="1" name="Broken" ordinaryFormVersion="2.1"><InvalidProperty/></Form>]=])
run_cli(1 "directory build invalid ordinary XML in second form" build "${tree_bad}" "${tree_bad_output}" --json)
require_contains("${CLI_STDOUT}" "OOF2002" "directory failure preserved the ordinary XML schema diagnostic")
require_contains("${CLI_STDOUT}" "CommonForms/ZBroken/Ext/Form.xml" "directory schema failure identifies the failing form")
file(GLOB tree_entries_after "${tree_case}/*" "${tree_case}/.*")
if(EXISTS "${tree_bad_output}" OR NOT tree_entries_before STREQUAL tree_entries_after)
  message(FATAL_ERROR "directory schema failure left output or staging files: ${tree_entries_after}")
endif()
file(WRITE "${tree_bad}/CommonForms/ZBroken/Ext/Form.xml" [=[<Form id="1" name="Broken"/>]=])
run_cli(1 "directory build rejects an ordinary form missing its version" build "${tree_bad}" "${tree_bad_output}" --json)
require_contains("${CLI_STDOUT}" "OOF2002" "directory failure preserved the missing version diagnostic")
if(EXISTS "${tree_bad_output}")
  message(FATAL_ERROR "ordinary form without a version produced a destination")
endif()

file(REMOVE "${tree_bad}/CommonForms/ZBroken/Ext/Form/Module.bsl")
file(MAKE_DIRECTORY "${tree_bad}/CommonForms/ZZInvalid/Ext")
configure_file("${tree_xml}/${tree_plain}/Form.xml" "${tree_bad}/CommonForms/ZBroken/Ext/Form.xml" COPYONLY)
file(WRITE "${tree_bad}/CommonForms/ZZInvalid/Ext/Form.xml" "<Form")
file(GLOB tree_entries_before "${tree_case}/*" "${tree_case}/.*")
run_cli(1 "directory build reports both broken forms" build "${tree_bad}" "${tree_bad_output}" --json)
string(JSON tree_issue_count LENGTH "${CLI_STDOUT}" diagnostics)
require_contains("${CLI_STDOUT}" "OOF0005" "missing module diagnostic")
require_contains("${CLI_STDOUT}" "CommonForms/ZBroken/Ext/Form" "first build diagnostic")
require_contains("${CLI_STDOUT}" "OOF0004" "malformed XML diagnostic")
require_contains("${CLI_STDOUT}" "CommonForms/ZZInvalid/Ext/Form.xml" "second build diagnostic")
file(GLOB tree_entries_after "${tree_case}/*" "${tree_case}/.*")
if(NOT tree_issue_count EQUAL 2 OR EXISTS "${tree_bad_output}" OR NOT tree_entries_before STREQUAL tree_entries_after)
  message(FATAL_ERROR "directory build must report both failures and remove its staging tree")
endif()

run_cli(1 "directory dump cannot publish inside the input" dump "${tree_bin}" "${tree_bin}/nested" --json)
if(EXISTS "${tree_bin}/nested")
  message(FATAL_ERROR "directory dump wrote inside its input")
endif()
file(WRITE "${tree_bin}/${tree_plain}/Form.xml" "${managed_form}")
run_cli(1 "directory dump cannot overwrite a neighboring managed form" dump "${tree_bin}" "${tree_bad_output}" --json)
require_contains("${CLI_STDOUT}" "${tree_plain}/Form.xml" "directory collision identifies the conflicting form")
require_file_equals("${tree_bin}/${tree_plain}/Form.xml" "${managed_form}" "directory collision preserved input XML bytes")
if(EXISTS "${tree_bad_output}")
  message(FATAL_ERROR "directory collision produced a destination")
endif()

set(tree_bad_bin "${tree_case}/bad-binaries")
file(MAKE_DIRECTORY "${tree_bad_bin}/CommonForms/First/Ext" "${tree_bad_bin}/CommonForms/Second/Ext")
file(WRITE "${tree_bad_bin}/CommonForms/First/Ext/Form.bin" "broken A")
file(WRITE "${tree_bad_bin}/CommonForms/Second/Ext/Form.bin" "broken B")
file(GLOB tree_entries_before "${tree_case}/*" "${tree_case}/.*")
run_cli(1 "directory dump reports both broken forms" dump "${tree_bad_bin}" "${tree_bad_output}" --json)
string(JSON tree_issue_count LENGTH "${CLI_STDOUT}" diagnostics)
require_contains("${CLI_STDOUT}" "CommonForms/First/Ext/Form.bin" "first binary diagnostic")
require_contains("${CLI_STDOUT}" "CommonForms/Second/Ext/Form.bin" "second binary diagnostic")
file(GLOB tree_entries_after "${tree_case}/*" "${tree_case}/.*")
if(NOT tree_issue_count EQUAL 2 OR EXISTS "${tree_bad_output}" OR NOT tree_entries_before STREQUAL tree_entries_after)
  message(FATAL_ERROR "directory dump must report both failures and remove its staging tree")
endif()

file(MAKE_DIRECTORY "${tree_bad_bin}/CommonForms/Good/Ext" "${tree_bad_bin}/CommonForms/First/Ext/Form")
configure_file("${first_bin}" "${tree_bad_bin}/CommonForms/Good/Ext/Form.bin" COPYONLY)
file(WRITE "${tree_bad_bin}/CommonForms/First.xml" "${tree_metadata}")
file(WRITE "${tree_bad_bin}/CommonForms/First/Ext/Form/Module.bsl" "rejected sidecar")
run_cli(1 "strict directory dump counts successful and failed forms" dump "${tree_bad_bin}" "${tree_bad_output}" --json)
string(JSON strict_converted GET "${CLI_STDOUT}" convertedForms)
string(JSON strict_failed GET "${CLI_STDOUT}" failedForms)
string(JSON strict_ok GET "${CLI_STDOUT}" ok)
string(JSON strict_output ERROR_VARIABLE strict_output_error GET "${CLI_STDOUT}" output)
if(strict_ok OR NOT strict_converted EQUAL 1 OR NOT strict_failed EQUAL 2
    OR NOT strict_output_error OR EXISTS "${tree_bad_output}")
  message(FATAL_ERROR "strict dump must report totals without publishing an output tree")
endif()
set(tree_draft "${tree_case}/draft")
run_cli(1 "draft directory dump publishes the available result" dump "${tree_bad_bin}" "${tree_draft}" --draft --json)
string(JSON draft_converted GET "${CLI_STDOUT}" convertedForms)
string(JSON draft_failed GET "${CLI_STDOUT}" failedForms)
string(JSON draft_ok GET "${CLI_STDOUT}" ok)
if(draft_ok OR NOT draft_converted EQUAL 1 OR NOT draft_failed EQUAL 2
    OR EXISTS "${tree_draft}/CommonForms/First.xml" OR EXISTS "${tree_draft}/CommonForms/First"
    OR EXISTS "${tree_draft}/CommonForms/Second")
  message(FATAL_ERROR "draft dump must report both failures and exclude their form files")
endif()
require_contains("${CLI_STDOUT}" "CommonForms/First/Ext/Form.bin" "draft first failure")
require_contains("${CLI_STDOUT}" "CommonForms/Second/Ext/Form.bin" "draft second failure")
require_file_equals("${tree_draft}/CommonForms/Good/Ext/Form/Module.bsl" "${module_text}" "draft tree module")

set(draft_good "${tree_draft}/CommonForms/Good/Ext/Form.xml")
file(WRITE "${draft_good}" "${partial_xml}")
file(MAKE_DIRECTORY "${tree_draft}/CommonForms/Bad/Ext")
file(WRITE "${tree_draft}/CommonForms/Bad/Ext/Form.xml" "<Form")
run_cli(1 "draft directory build keeps good form" build "${tree_draft}" "${tree_case}/draft-rebuilt" --draft --json)
require_contains("${CLI_STDOUT}" "CommonForms/Bad/Ext/Form.xml" "draft build failure path")
require_contains("${CLI_STDOUT}" "OOF1140" "draft tree build reports the incomplete source")
if(EXISTS "${tree_case}/draft-rebuilt/CommonForms/Bad")
  message(FATAL_ERROR "draft build must exclude the failed source form")
endif()
run_cli(0 "read draft tree binary" dump "${tree_case}/draft-rebuilt/CommonForms/Good/Ext/Form.bin"
  "${tree_case}/draft-rebuilt-check/Form.xml")
require_file_equals("${tree_case}/draft-rebuilt-check/Form.xml" "${final_xml_text}" "draft tree named model")

set(draft_with_labels "${test_root}/draft-with-labels")
file(MAKE_DIRECTORY "${draft_with_labels}/Form")
file(WRITE "${draft_with_labels}/Form.xml" [=[
<Form id="1" name="Form" ordinaryFormVersion="2.1" reconstructionComplete="false">
  <Attributes><Attribute id="2" name="Records"><TypeDomain>
    <Entry term="object" typeUuid="11111111-1111-4111-8111-111111111111" typeName="InformationRegisterRecordSet.Probe"/>
  </TypeDomain></Attribute></Attributes>
  <ChildItems><Table id="3" name="Records"><DataPath attributeId="2"/><Position/><Columns>
    <Column name="Measure" id="0"><Source>
      <MetadataField name="Measure" uuid="22222222-2222-4222-8222-222222222222"/>
    </Source><Header/></Column>
    <Column name="Period" id="1"><Source><MetadataField name="Period"/></Source><Header/></Column>
  </Columns><InformationRegisterRecordSetTableExtension/></Table>
    <LabelDecoration id="4" name="Caption"><DataPath attributeId="2">
      <Member uuid="22222222-2222-4222-8222-222222222222"><TypeDomain>
        <Entry term="string" length="20"/>
      </TypeDomain></Member>
    </DataPath><Position/><HorizontalAlign type="HorizontalAlign" member="Left"/></LabelDecoration>
    <ChoiceField id="5" name="Choice"><DataPath attributeId="2">
      <Member uuid="22222222-2222-4222-8222-222222222222"><TypeDomain>
        <Entry term="string" length="20"/>
      </TypeDomain></Member>
    </DataPath><Position/></ChoiceField>
  </ChildItems>
</Form>
]=])
file(WRITE "${draft_with_labels}/Form/Module.bsl" "${module_text}")
run_cli(0 "draft build compares metadata identities without an index" build "${draft_with_labels}/Form.xml"
  "${draft_with_labels}/Form.bin" --draft --json)
require_contains("${CLI_STDOUT}" "OOF1140" "draft build retains the incomplete source warning")
run_cli(0 "read index-free draft binary" dump "${draft_with_labels}/Form.bin"
  "${draft_with_labels}/Restored.xml")
file(READ "${draft_with_labels}/Restored.xml" draft_identity_xml)
require_contains("${draft_identity_xml}" "typeUuid=\"11111111-1111-4111-8111-111111111111\"" "draft source type identity")
require_contains("${draft_identity_xml}" "<MetadataField uuid=\"22222222-2222-4222-8222-222222222222\"/>" "draft field identity")
require_contains("${draft_identity_xml}" "<MetadataField name=\"Period\"/>" "draft standard field name")
require_contains("${draft_identity_xml}" "<Member uuid=\"22222222-2222-4222-8222-222222222222\"/>" "draft contextual field identity")
require_file_equals("${draft_with_labels}/Restored/Module.bsl" "${module_text}" "index-free draft module")

set(list_filter_case "${test_root}/list-filter")
file(MAKE_DIRECTORY "${list_filter_case}/Form")
file(WRITE "${list_filter_case}/Form.xml" [=[
<Form id="1" name="Form" ordinaryFormVersion="2.1">
  <MainAttribute attributeId="2"/>
  <CatalogListFormExtension/>
  <Attributes><Attribute id="2" name="Rows"><TypeDomain>
    <Entry term="object" typeUuid="11111111-1111-4111-8111-111111111111"/>
  </TypeDomain></Attribute></Attributes>
  <ChildItems>
    <CheckBox id="3" name="UseDescription"><DataPath attributeId="2">
      <Member>Filter</Member><Member>Description</Member><Member>Use</Member>
    </DataPath><Position/></CheckBox>
    <CheckBox id="4" name="UseCustomField"><DataPath attributeId="2">
      <Member>Filter</Member><Member name="CustomField" uuid="22222222-2222-4222-8222-222222222222"/><Member>Use</Member>
    </DataPath><Position/></CheckBox>
  </ChildItems>
</Form>
]=])
file(WRITE "${list_filter_case}/Form/Module.bsl" "${module_text}")
run_cli(0 "build list filters from named XML without metadata" build
  "${list_filter_case}/Form.xml" "${list_filter_case}/Form.bin" --json)
run_cli(0 "dump standard and configured list filters without metadata" dump
  "${list_filter_case}/Form.bin" "${list_filter_case}/Restored.xml" --json)
file(READ "${list_filter_case}/Restored.xml" list_filter_xml)
require_contains("${list_filter_xml}" "<Member>Filter</Member>" "list filter segment")
require_contains("${list_filter_xml}" "<Member>Description</Member>" "standard filter field")
require_contains("${list_filter_xml}" "<Member uuid=\"22222222-2222-4222-8222-222222222222\"/>" "configured filter field")
require_file_equals("${list_filter_case}/Restored/Module.bsl" "${module_text}" "index-free list filter module")
run_cli(0 "rebuild list filters from index-free readback" build
  "${list_filter_case}/Restored.xml" "${list_filter_case}/Restored.bin" --json)

message(STATUS "CLI integration: PASS")
