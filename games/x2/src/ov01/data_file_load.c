#include "common.h"
#include "main/se_bank_load.h"
#include "main/game_data.h"
#include "main/xgl_cd_arena.h"
#include "ov01/data_file_load.h"
#include "ov01/data_unit_org_get.h"
#include "ov01/calc.h"
#include "ov01/unit_cmd.h"
#include "ov01/scene_script.h"
#include "ov01/handle_table.h"
#include "ov01/handle_state.h"
#include "main/xgl_cd.h"
#include "ov01/unit_tbl.h"
#include "ov01/data_record_get.h"
#include "main/xgl_flags.h"
#include "main/res_get_path.h"
#include "main/sef.h"
#include "ov01/effect_pos.h"
#include "x2_release.h"

/*
 * The name strings of the data tables (model, motion, voice and map names, battle paths): the tables
 * themselves are in the overlay .data, which the TU map does not split per file yet, so they reach these strings
 * by name.
 */
const char x2_battleDataFilePath[] = "yamamoto\\batdat.us";
const char x2_battleStatTexturePath[] = "yamamoto\\stat\\stat.xtx";
const char x2_faceAllMotionPath[] = "motion\\face_all.fap";
const char x2_battleSeName[] = "bts_se";
const char x2_thinkFilePath[] = "yamamoto\\think\\think";
const char x2_thinkJpFilePath[] = "yamamoto\\think\\jp\\think";
const char x2_modelDirPath[] = "model\\";
const char x2_pxyExtensionName[] = ".pxy";
const char x2_txyExtensionName[] = ".txy";
const char x2_xhrExtensionName[] = ".xhr";
const char x2_epfExtensionName[] = ".epf";
const char x2_motionDirPath[] = "yamamoto\\mot\\";
const char x2_xapExtensionName[] = ".xap";
const char x2_battleDirPath[] = "battle/";
const char x2_battleVoiceDirPath[] = "sound\\vsf\\battle\\";
const char x2_vsfExtensionName[] = ".vsf";
const char x2_prjExtensionName[] = ".prj";
const char x2_mapDirPath[] = "yamamoto\\map\\";
const char x2_roboPcRoboPcr05Br01Name[] = "robo\\pc_robo\\pcr05_br01";
const char x2_roboPcRoboPcr05Sh01Name[] = "robo\\pc_robo\\pcr05_sh01";
const char x2_roboPcRoboPcr05Mg01Name[] = "robo\\pc_robo\\pcr05_mg01";
const char x2_charPcJrGun01bName[] = "char\\pc\\jr_gun01b";
const char x2_charPcMmYm01Name[] = "char\\pc\\mm_ym01";
const char x2_charPcJinSayaName[] = "char\\pc\\jin_saya";
const char x2_charPcJinSw01Name[] = "char\\pc\\jin_sw01";
const char x2_charPcShBox01Name[] = "char\\pc\\sh_box01";
const char x2_charPcKosSw03Name[] = "char\\pc\\kos_sw03";
const char x2_charPcKosSw01Name[] = "char\\pc\\kos_sw01";
const char x2_charPcKosHw02Name[] = "char\\pc\\kos_hw02";
const char x2_charPcKosHw01Name[] = "char\\pc\\kos_hw01";
const char x2_gattai03Name[] = "gattai03";
const char x2_gattai02Name[] = "gattai02";
const char x2_gattai01Name[] = "gattai01";
const char x2_db16Name[] = "db16";
const char x2_db15Name[] = "db15";
const char x2_db14Name[] = "db14";
const char x2_db13Name[] = "db13";
const char x2_db12Name[] = "db12";
const char x2_db11Name[] = "db11";
const char x2_db10Name[] = "db10";
const char x2_db09Name[] = "db09";
const char x2_db08Name[] = "db08";
const char x2_db07Name[] = "db07";
const char x2_db06Name[] = "db06";
const char x2_db05Name[] = "db05";
const char x2_db04Name[] = "db04";
const char x2_db03Name[] = "db03";
const char x2_db02Name[] = "db02";
const char x2_db01Name[] = "db01";
const char x2_pcr05Sp07Name[] = "pcr05_sp07";
const char x2_pcr05Sp06Name[] = "pcr05_sp06";
const char x2_pcr05Sp05Name[] = "pcr05_sp05";
const char x2_pcr05Sp04Name[] = "pcr05_sp04";
const char x2_pcr05Sp03Name[] = "pcr05_sp03";
const char x2_pcr05Sp02Name[] = "pcr05_sp02";
const char x2_pcr05Sp01Name[] = "pcr05_sp01";
const char x2_pcr03Sp07Name[] = "pcr03_sp07";
const char x2_pcr03Sp06Name[] = "pcr03_sp06";
const char x2_pcr03Sp05Name[] = "pcr03_sp05";
const char x2_pcr03Sp04Name[] = "pcr03_sp04";
const char x2_pcr03Sp03Name[] = "pcr03_sp03";
const char x2_pcr03Sp02Name[] = "pcr03_sp02";
const char x2_pcr03Sp01Name[] = "pcr03_sp01";
const char x2_pcr02Sp07Name[] = "pcr02_sp07";
const char x2_pcr02Sp06Name[] = "pcr02_sp06";
const char x2_pcr02Sp05Name[] = "pcr02_sp05";
const char x2_pcr02Sp04Name[] = "pcr02_sp04";
const char x2_pcr02Sp03Name[] = "pcr02_sp03";
const char x2_pcr02Sp02Name[] = "pcr02_sp02";
const char x2_pcr02Sp01Name[] = "pcr02_sp01";
const char x2_kosmSp04Name[] = "kosm_sp04";
const char x2_kosmSp03Name[] = "kosm_sp03";
const char x2_kosmSp02Name[] = "kosm_sp02";
const char x2_kosmSp01Name[] = "kosm_sp01";
const char x2_jrGun02Name[] = "jr_gun02";
const char x2_jrGun01Name[] = "jr_gun01";
const char x2_mmYm01Name[] = "mm_ym01";
const char x2_jinSayaName[] = "jin_saya";
const char x2_jinSw01Name[] = "jin_sw01";
const char x2_shBox01Name[] = "sh_box01";
const char x2_bos031Name[] = "bos031";
const char x2_bos030Name[] = "bos030";
const char x2_bos029Name[] = "bos029";
const char x2_bos028Name[] = "bos028";
const char x2_bos027Name[] = "bos027";
const char x2_bos026Name[] = "bos026";
const char x2_bos025Name[] = "bos025";
const char x2_bos024Name[] = "bos024";
const char x2_bos023Name[] = "bos023";
const char x2_bos022Name[] = "bos022";
const char x2_bos021Name[] = "bos021";
const char x2_bos020Name[] = "bos020";
const char x2_bos019Name[] = "bos019";
const char x2_bos018Name[] = "bos018";
const char x2_bos017Name[] = "bos017";
const char x2_bos016Name[] = "bos016";
const char x2_bos015Name[] = "bos015";
const char x2_bos014Name[] = "bos014";
const char x2_bos013Name[] = "bos013";
const char x2_bos012Name[] = "bos012";
const char x2_bos011Name[] = "bos011";
const char x2_bos010Name[] = "bos010";
const char x2_bos009Name[] = "bos009";
const char x2_bos008Name[] = "bos008";
const char x2_bos007Name[] = "bos007";
const char x2_bos006Name[] = "bos006";
const char x2_bos005Name[] = "bos005";
const char x2_bos004Name[] = "bos004";
const char x2_bos003Name[] = "bos003";
const char x2_bos002Name[] = "bos002";
const char x2_bos001Name[] = "bos001";
const char x2_mon004Name[] = "mon004";
const char x2_mon003Name[] = "mon003";
const char x2_mon002Name[] = "mon002";
const char x2_mon001Name[] = "mon001";
const char x2_vma003Name[] = "vma003";
const char x2_vma002Name[] = "vma002";
const char x2_vma001Name[] = "vma001";
const char x2_uso012Name[] = "uso012";
const char x2_uso011Name[] = "uso011";
const char x2_uso010Name[] = "uso010";
const char x2_uso009Name[] = "uso009";
const char x2_uso008Name[] = "uso008";
const char x2_uso007Name[] = "uso007";
const char x2_uso006Name[] = "uso006";
const char x2_uso005Name[] = "uso005";
const char x2_uso004Name[] = "uso004";
const char x2_uso003Name[] = "uso003";
const char x2_uso002Name[] = "uso002";
const char x2_uso001Name[] = "uso001";
const char x2_uro015Name[] = "uro015";
const char x2_uro014Name[] = "uro014";
const char x2_uro013Name[] = "uro013";
const char x2_uro012Name[] = "uro012";
const char x2_uro011Name[] = "uro011";
const char x2_uro010Name[] = "uro010";
const char x2_uro009Name[] = "uro009";
const char x2_uro008Name[] = "uro008";
const char x2_uro007Name[] = "uro007";
const char x2_uro006Name[] = "uro006";
const char x2_uro005Name[] = "uro005";
const char x2_uro004Name[] = "uro004";
const char x2_uro003Name[] = "uro003";
const char x2_uro002Name[] = "uro002";
const char x2_uro001Name[] = "uro001";
const char x2_uma013Name[] = "uma013";
const char x2_uma012Name[] = "uma012";
const char x2_uma011Name[] = "uma011";
const char x2_uma010Name[] = "uma010";
const char x2_uma009Name[] = "uma009";
const char x2_uma008Name[] = "uma008";
const char x2_uma007Name[] = "uma007";
const char x2_uma006Name[] = "uma006";
const char x2_uma005Name[] = "uma005";
const char x2_uma004Name[] = "uma004";
const char x2_uma003Name[] = "uma003";
const char x2_uma002Name[] = "uma002";
const char x2_uma001Name[] = "uma001";
const char x2_cre018Name[] = "cre018";
const char x2_cre017Name[] = "cre017";
const char x2_cre016Name[] = "cre016";
const char x2_cre015Name[] = "cre015";
const char x2_cre014Name[] = "cre014";
const char x2_cre013Name[] = "cre013";
const char x2_cre012Name[] = "cre012";
const char x2_cre011Name[] = "cre011";
const char x2_cre010Name[] = "cre010";
const char x2_cre009Name[] = "cre009";
const char x2_cre008Name[] = "cre008";
const char x2_cre007Name[] = "cre007";
const char x2_cre006Name[] = "cre006";
const char x2_cre005Name[] = "cre005";
const char x2_cre004Name[] = "cre004";
const char x2_cre003Name[] = "cre003";
const char x2_cre002Name[] = "cre002";
const char x2_cre001Name[] = "cre001";
const char x2_gno019Name[] = "gno019";
const char x2_gno018Name[] = "gno018";
const char x2_gno017Name[] = "gno017";
const char x2_gno016Name[] = "gno016";
const char x2_gno015Name[] = "gno015";
const char x2_gno014Name[] = "gno014";
const char x2_gno013Name[] = "gno013";
const char x2_gno012Name[] = "gno012";
const char x2_gno011Name[] = "gno011";
const char x2_gno010Name[] = "gno010";
const char x2_gno009Name[] = "gno009";
const char x2_gno008Name[] = "gno008";
const char x2_gno007Name[] = "gno007";
const char x2_gno006Name[] = "gno006";
const char x2_gno005Name[] = "gno005";
const char x2_gno004Name[] = "gno004";
const char x2_gno003Name[] = "gno003";
const char x2_gno002Name[] = "gno002";
const char x2_gno001Name[] = "gno001";
const char x2_pcr05Name[] = "pcr05";
const char x2_pcr03Name[] = "pcr03";
const char x2_pcr02Name[] = "pcr02";
const char x2_jr00Name[] = "jr00";
const char x2_momo00Name[] = "momo00";
const char x2_zigg00Name[] = "zigg00";
const char x2_jin00Name[] = "jin00";
const char x2_shio00Name[] = "shio00";
const char x2_kosm00Name[] = "kosm00";
const char x2_chao00Name[] = "chao00";
const char x2_bspB01Name[] = "BSP_B01";
const char x2_batleBgName[] = "batle_bg";
const char x2_midB05Name[] = "MID_B05";
const char x2_e2Eve27Name[] = "E2_EVE27";
const char x2_excB09Name[] = "EXC_B09";
const char x2_excB08Name[] = "EXC_B08";
const char x2_excB07Name[] = "EXC_B07";
const char x2_ravB04Name[] = "RAV_B04";
const char x2_midB06Name[] = "MID_B06";
const char x2_exdB01Name[] = "EXD_B01";
const char x2_e2Jsy06Name[] = "E2_JSY06";
const char x2_omgB05Name[] = "OMG_B05";
const char x2_e2Omg18Name[] = "E2_OMG18";
const char x2_omgB06Name[] = "OMG_B06";
const char x2_ravB05Name[] = "RAV_B05";
const char x2_e2SuiB04Name[] = "E2_SUI_B04";
const char x2_e2Olm15Name[] = "E2_OLM15";
const char x2_e2Olm09Name[] = "E2_OLM09";
const char x2_e2Olm05Name[] = "E2_OLM05";
const char x2_e2Syd02Name[] = "E2_SYD02";
const char x2_mom2B04Name[] = "MOM2_B04";
const char x2_mom1B04Name[] = "MOM1_B04";
const char x2_e2Mil15Name[] = "E2_MIL15";
const char x2_e2Mid09Name[] = "E2_MID09";
const char x2_e2Mid06Name[] = "E2_MID06";
const char x2_e2KmlB04Name[] = "E2_KML_B04";
const char x2_excB06Name[] = "EXC_B06";
const char x2_excB05Name[] = "EXC_B05";
const char x2_excB04Name[] = "EXC_B04";
const char x2_excB03Name[] = "EXC_B03";
const char x2_excB02Name[] = "EXC_B02";
const char x2_excB01Name[] = "EXC_B01";
const char x2_exbB01Name[] = "EXB_B01";
const char x2_exaB02Name[] = "EXA_B02";
const char x2_exaB01Name[] = "EXA_B01";
const char x2_omgB04Name[] = "OMG_B04";
const char x2_omgB03Name[] = "OMG_B03";
const char x2_omgB02Name[] = "OMG_B02";
const char x2_omgB01Name[] = "OMG_B01";
const char x2_ravB03Name[] = "RAV_B03";
const char x2_ravB02Name[] = "RAV_B02";
const char x2_ravB01Name[] = "RAV_B01";
const char x2_suiB03Name[] = "SUI_B03";
const char x2_suiB02Name[] = "SUI_B02";
const char x2_suiB01Name[] = "SUI_B01";
const char x2_olmB05Name[] = "OLM_B05";
const char x2_olmB04Name[] = "OLM_B04";
const char x2_olmB03Name[] = "OLM_B03";
const char x2_olmB02Name[] = "OLM_B02";
const char x2_olmB01Name[] = "OLM_B01";
const char x2_spaB01Name[] = "SPA_B01";
const char x2_sydB03Name[] = "SYD_B03";
const char x2_sydB02Name[] = "SYD_B02";
const char x2_sydB01Name[] = "SYD_B01";
const char x2_mom2B03Name[] = "MOM2_B03";
const char x2_mom2B02Name[] = "MOM2_B02";
const char x2_mom2B01Name[] = "MOM2_B01";
const char x2_mom1B03Name[] = "MOM1_B03";
const char x2_mom1B02Name[] = "MOM1_B02";
const char x2_mom1B01Name[] = "MOM1_B01";
const char x2_midB04Name[] = "MID_B04";
const char x2_midB03Name[] = "MID_B03";
const char x2_midB02Name[] = "MID_B02";
const char x2_midB01Name[] = "MID_B01";
const char x2_kmlB03Name[] = "KML_B03";
const char x2_kmlB02Name[] = "KML_B02";
const char x2_kmlB01Name[] = "KML_B01";
const char x2_jrName[] = "jr";
const char x2_momoName[] = "momo";
const char x2_ziggyName[] = "ziggy";
const char x2_jinName[] = "jin";
const char x2_shionName[] = "shion";
const char x2_kosmosName[] = "kosmos";
const char x2_chaosName[] = "chaos";
const char x2_eth110Name[] = "eth110";
const char x2_eth109Name[] = "eth109";
const char x2_eth108Name[] = "eth108";
const char x2_eth107Name[] = "eth107";
const char x2_eth106Name[] = "eth106";
const char x2_eth105Name[] = "eth105";
const char x2_eth104Name[] = "eth104";
const char x2_eth103Name[] = "eth103";
const char x2_eth102Name[] = "eth102";
const char x2_eth101Name[] = "eth101";
const char x2_eth100Name[] = "eth100";
const char x2_eth099Name[] = "eth099";
const char x2_eth098Name[] = "eth098";
const char x2_eth097Name[] = "eth097";
const char x2_eth096Name[] = "eth096";
const char x2_eth095Name[] = "eth095";
const char x2_eth094Name[] = "eth094";
const char x2_eth093Name[] = "eth093";
const char x2_eth092Name[] = "eth092";
const char x2_eth091Name[] = "eth091";
const char x2_eth090Name[] = "eth090";
const char x2_eth089Name[] = "eth089";
const char x2_eth088Name[] = "eth088";
const char x2_eth087Name[] = "eth087";
const char x2_eth086Name[] = "eth086";
const char x2_eth085Name[] = "eth085";
const char x2_eth084Name[] = "eth084";
const char x2_eth083Name[] = "eth083";
const char x2_eth082Name[] = "eth082";
const char x2_eth081Name[] = "eth081";
const char x2_eth080Name[] = "eth080";
const char x2_eth079Name[] = "eth079";
const char x2_eth078Name[] = "eth078";
const char x2_eth077Name[] = "eth077";
const char x2_eth076Name[] = "eth076";
const char x2_eth075Name[] = "eth075";
const char x2_eth074Name[] = "eth074";
const char x2_eth073Name[] = "eth073";
const char x2_eth072Name[] = "eth072";
const char x2_eth071Name[] = "eth071";
const char x2_eth070Name[] = "eth070";
const char x2_eth069Name[] = "eth069";
const char x2_eth068Name[] = "eth068";
const char x2_eth067Name[] = "eth067";
const char x2_eth066Name[] = "eth066";
const char x2_eth065Name[] = "eth065";
const char x2_eth064Name[] = "eth064";
const char x2_eth063Name[] = "eth063";
const char x2_eth062Name[] = "eth062";
const char x2_eth061Name[] = "eth061";
const char x2_eth060Name[] = "eth060";
const char x2_eth059Name[] = "eth059";
const char x2_eth058Name[] = "eth058";
const char x2_eth057Name[] = "eth057";
const char x2_eth056Name[] = "eth056";
const char x2_eth055Name[] = "eth055";
const char x2_eth054Name[] = "eth054";
const char x2_eth053Name[] = "eth053";
const char x2_eth052Name[] = "eth052";
const char x2_eth051Name[] = "eth051";
const char x2_eth050Name[] = "eth050";
const char x2_eth049Name[] = "eth049";
const char x2_eth048Name[] = "eth048";
const char x2_eth047Name[] = "eth047";
const char x2_eth046Name[] = "eth046";
const char x2_eth045Name[] = "eth045";
const char x2_eth044Name[] = "eth044";
const char x2_eth043Name[] = "eth043";
const char x2_eth042Name[] = "eth042";
const char x2_eth041Name[] = "eth041";
const char x2_eth040Name[] = "eth040";
const char x2_eth039Name[] = "eth039";
const char x2_eth038Name[] = "eth038";
const char x2_eth037Name[] = "eth037";
const char x2_eth036Name[] = "eth036";
const char x2_eth035Name[] = "eth035";
const char x2_eth034Name[] = "eth034";
const char x2_eth033Name[] = "eth033";
const char x2_eth032Name[] = "eth032";
const char x2_eth031Name[] = "eth031";
const char x2_eth030Name[] = "eth030";
const char x2_eth029Name[] = "eth029";
const char x2_eth028Name[] = "eth028";
const char x2_eth027Name[] = "eth027";
const char x2_eth026Name[] = "eth026";
const char x2_eth025Name[] = "eth025";
const char x2_eth024Name[] = "eth024";
const char x2_eth023Name[] = "eth023";
const char x2_eth022Name[] = "eth022";
const char x2_eth021Name[] = "eth021";
const char x2_eth020Name[] = "eth020";
const char x2_eth019Name[] = "eth019";
const char x2_eth018Name[] = "eth018";
const char x2_eth017Name[] = "eth017";
const char x2_eth016Name[] = "eth016";
const char x2_eth015Name[] = "eth015";
const char x2_eth014Name[] = "eth014";
const char x2_eth013Name[] = "eth013";
const char x2_eth012Name[] = "eth012";
const char x2_eth011Name[] = "eth011";
const char x2_eth010Name[] = "eth010";
const char x2_eth009Name[] = "eth009";
const char x2_eth008Name[] = "eth008";
const char x2_eth007Name[] = "eth007";
const char x2_eth006Name[] = "eth006";
const char x2_eth005Name[] = "eth005";
const char x2_eth004Name[] = "eth004";
const char x2_eth003Name[] = "eth003";
const char x2_eth002Name[] = "eth002";
const char x2_eth001Name[] = "eth001";
const char x2_itm40Name[] = "itm40";
const char x2_itm39Name[] = "itm39";
const char x2_itm38Name[] = "itm38";
const char x2_itm37Name[] = "itm37";
const char x2_itm36Name[] = "itm36";
const char x2_itm35Name[] = "itm35";
const char x2_itm34Name[] = "itm34";
const char x2_itm33Name[] = "itm33";
const char x2_itm32Name[] = "itm32";
const char x2_itm31Name[] = "itm31";
const char x2_itm30Name[] = "itm30";
const char x2_itm29Name[] = "itm29";
const char x2_itm28Name[] = "itm28";
const char x2_itm27Name[] = "itm27";
const char x2_itm26Name[] = "itm26";
const char x2_itm25Name[] = "itm25";
const char x2_itm24Name[] = "itm24";
const char x2_itm23Name[] = "itm23";
const char x2_itm22Name[] = "itm22";
const char x2_itm21Name[] = "itm21";
const char x2_itm20Name[] = "itm20";
const char x2_itm19Name[] = "itm19";
const char x2_itm18Name[] = "itm18";
const char x2_itm17Name[] = "itm17";
const char x2_itm16Name[] = "itm16";
const char x2_itm15Name[] = "itm15";
const char x2_itm14Name[] = "itm14";
const char x2_itm13Name[] = "itm13";
const char x2_itm12Name[] = "itm12";
const char x2_itm11Name[] = "itm11";
const char x2_itm10Name[] = "itm10";
const char x2_itm09Name[] = "itm09";
const char x2_itm08Name[] = "itm08";
const char x2_itm07Name[] = "itm07";
const char x2_itm06Name[] = "itm06";
const char x2_itm05Name[] = "itm05";
const char x2_itm04Name[] = "itm04";
const char x2_itm03Name[] = "itm03";
const char x2_itm02Name[] = "itm02";
const char x2_itm01Name[] = "itm01";
const char x2_kosSp04Name[] = "kos_sp04";
const char x2_kosSp03Name[] = "kos_sp03";
const char x2_kosSp02Name[] = "kos_sp02";
const char x2_kosSp01Name[] = "kos_sp01";
const char x2_pcr05Sp072Name[] = "pcr05_sp072";
const char x2_pcr05Sp061Name[] = "pcr05_sp061";
const char x2_pcr05Sp063Name[] = "pcr05_sp063";
const char x2_pcr05Sp054Name[] = "pcr05_sp054";
const char x2_pcr05Sp043Name[] = "pcr05_sp043";
const char x2_pcr05Sp032Name[] = "pcr05_sp032";
const char x2_pcr05Sp021Name[] = "pcr05_sp021";
const char x2_pcr05Sp014Name[] = "pcr05_sp014";
const char x2_pcr05Sp012Name[] = "pcr05_sp012";
const char x2_pcr05Sp011Name[] = "pcr05_sp011";
const char x2_pcr05Sp013Name[] = "pcr05_sp013";
const char x2_pcr03Sp074Name[] = "pcr03_sp074";
const char x2_pcr03Sp064Name[] = "pcr03_sp064";
const char x2_pcr03Sp062Name[] = "pcr03_sp062";
const char x2_pcr03Sp061Name[] = "pcr03_sp061";
const char x2_pcr03Sp063Name[] = "pcr03_sp063";
const char x2_pcr03Sp054Name[] = "pcr03_sp054";
const char x2_pcr03Sp043Name[] = "pcr03_sp043";
const char x2_pcr03Sp032Name[] = "pcr03_sp032";
const char x2_pcr03Sp021Name[] = "pcr03_sp021";
const char x2_pcr03Sp014Name[] = "pcr03_sp014";
const char x2_pcr03Sp012Name[] = "pcr03_sp012";
const char x2_pcr03Sp011Name[] = "pcr03_sp011";
const char x2_pcr03Sp013Name[] = "pcr03_sp013";
const char x2_pcr02Sp072Name[] = "pcr02_sp072";
const char x2_pcr02Sp061Name[] = "pcr02_sp061";
const char x2_pcr02Sp054Name[] = "pcr02_sp054";
const char x2_pcr02Sp043Name[] = "pcr02_sp043";
const char x2_pcr02Sp032Name[] = "pcr02_sp032";
const char x2_pcr02Sp021Name[] = "pcr02_sp021";
const char x2_pcr02Sp014Name[] = "pcr02_sp014";
const char x2_pcr02Sp012Name[] = "pcr02_sp012";
const char x2_pcr02Sp011Name[] = "pcr02_sp011";
const char x2_pcr02Sp013Name[] = "pcr02_sp013";
const char x2_jrRecName[] = "jr_rec";
const char x2_jrDeadName[] = "jr_dead";
const char x2_jrChgName[] = "jr_chg";
const char x2_jrItm2Name[] = "jr_itm2";
const char x2_jrItm1Name[] = "jr_itm1";
const char x2_jrEth1Name[] = "jr_eth1";
const char x2_momRecName[] = "mom_rec";
const char x2_momDeadName[] = "mom_dead";
const char x2_momChgName[] = "mom_chg";
const char x2_momItm2Name[] = "mom_itm2";
const char x2_momItm1Name[] = "mom_itm1";
const char x2_momEth1Name[] = "mom_eth1";
const char x2_zigRecName[] = "zig_rec";
const char x2_zigDeadName[] = "zig_dead";
const char x2_zigChgName[] = "zig_chg";
const char x2_zigItm2Name[] = "zig_itm2";
const char x2_zigItm1Name[] = "zig_itm1";
const char x2_zigEth1Name[] = "zig_eth1";
const char x2_jinRecName[] = "jin_rec";
const char x2_jinDeadName[] = "jin_dead";
const char x2_jinChgName[] = "jin_chg";
const char x2_jinItm2Name[] = "jin_itm2";
const char x2_jinItm1Name[] = "jin_itm1";
const char x2_jinEth1Name[] = "jin_eth1";
const char x2_sioRecName[] = "sio_rec";
const char x2_sioDeadName[] = "sio_dead";
const char x2_sioChgName[] = "sio_chg";
const char x2_sioItm2Name[] = "sio_itm2";
const char x2_sioItm1Name[] = "sio_itm1";
const char x2_sioEth1Name[] = "sio_eth1";
const char x2_kosRecName[] = "kos_rec";
const char x2_kosDeadName[] = "kos_dead";
const char x2_kosChgName[] = "kos_chg";
const char x2_kosItm2Name[] = "kos_itm2";
const char x2_kosItm1Name[] = "kos_itm1";
const char x2_kosEth1Name[] = "kos_eth1";
const char x2_choRecName[] = "cho_rec";
const char x2_choDeadName[] = "cho_dead";
const char x2_choChgName[] = "cho_chg";
const char x2_choItm2Name[] = "cho_itm2";
const char x2_choItm1Name[] = "cho_itm1";
const char x2_choEth1Name[] = "cho_eth1";
const char x2_jrBstName[] = "jr_bst";
const char x2_momBstName[] = "mom_bst";
const char x2_zigBstName[] = "zig_bst";
const char x2_jinBstName[] = "jin_bst";
const char x2_sioBstName[] = "sio_bst";
const char x2_kosBstName[] = "kos_bst";
const char x2_choBstName[] = "cho_bst";
const char x2_jrBedName[] = "jr_bed";
const char x2_momBedName[] = "mom_bed";
const char x2_zigBedName[] = "zig_bed";
const char x2_jinBedName[] = "jin_bed";
const char x2_sioBedName[] = "sio_bed";
const char x2_kosBedName[] = "kos_bed";
const char x2_choBedName[] = "cho_bed";

/* Sizes and counts of the data loader (OV01 TU 8). */
#define DATA_FILE_BUF_SIZE 0x2E800
#define DATA_THINK_BUF_SIZE 0x12000
#define DATA_STAT_BUF_SIZE 0x41000
#define DATA_FACE_BUF_SIZE 0x8000
#define DATA_BATTLE_SE_PRJ_SIZE 0x800
#define DATA_BATTLE_SE_VSF_SIZE 0x1E800
#define DATA_ARENA_SIZE 0x11800
#define DATA_STREAM_SIZE 0x200000
#define DATA_STREAM_SMALL_SIZE 0x2A800
#define DATA_UNIT_HEAP_LARGE 0x12cc00
#define DATA_UNIT_HEAP_SIZE 0xc8800
#define DATA_UNIT_HEAP_CACHED_PART 0x57800
#define DATA_ID_COUNT 141
#define DATA_SLOT_COUNT 11
#define DATA_STREAM_COUNT 2
#define DATA_BATTLE_ID_COUNT 16
#define DATA_OTHER_ID_COUNT (DATA_ID_COUNT - DATA_BATTLE_ID_COUNT)
#define DATA_CD_SECTOR_SIZE 2048

void x2_dataFileBufAlloc(void);
int x2_dataUnitFileIdLoad(struct DataSlot *slot, int key, int index);
int x2_dataMotSetLoad(struct DataSlot *slot, int id, int index);
int x2_dataModelLoad(struct DataSlot *slot, int id, int index);
int x2_dataModelMotLoad(struct DataSlot *slot, int model_id, int index);
int x2_dataVoiceSetLoad(struct DataSlot *slot, int index);

static struct DataSlot dataSlotPool[DATA_SLOT_COUNT];
static struct DataStreamEntry dataStreamPool[DATA_STREAM_COUNT];
static struct DataEntry dataEntryBlock;
static struct DataFileRecord dataStatRecord;
static struct DataFileRecord dataFaceRecord;
static struct DataFileRecordPair dataBattleSeRecords;
static struct DataFileRecord dataThinkRecord;
static char dataPathBuf[256];
static char dataEntryPathBuf[256];

void x2_dataFileInit(void) {
    memset(dataSlotPool, 0, sizeof(dataSlotPool));
    memset(dataStreamPool, 0, sizeof(dataStreamPool));
    memset(&dataEntryBlock, 0, sizeof(dataEntryBlock));
    x2_dataCdSyncClear();
    x2_ov01HeapInit();
    x2_dataFileBufAlloc();
    x2_dataEntryBlockReset();
}

/* The buffer of the stat texture file and the face motion file: the buffer members of their file records. */
#define dataStatBuffer (dataStatRecord.buffer)
#define dataFaceHandle (dataFaceRecord.buffer)

struct XglTextureTransSet *x2_dataStatBufGet(void) {
    return (struct XglTextureTransSet *)dataStatBuffer;
}

void *x2_dataFaceHandleGet(void) {
    return dataFaceHandle;
}

void x2_dataFileBufLoad(struct DataFileRecord *file_record, const char *path, int size) {
    char *buffer;

    buffer = x2_ov01HeapAlloc(size);
    x2_dataFileLoadNB(path, buffer);
    file_record->buffer = buffer;
    file_record->size = size;
}

int x2_dataFileSlotLoad(struct DataFileRecord *file_record, char *path, char **next_buffer, int pass) {
    int size;

    if (pass == 0) {
        if (path != 0) {
            file_record->size =
                (x2_xglCdGetFileSize(path) + (DATA_CD_SECTOR_SIZE - 1)) / DATA_CD_SECTOR_SIZE * DATA_CD_SECTOR_SIZE;
            size = file_record->size;
        } else {
            file_record->size = 0;
            size = 0;
        }
        return size;
    }
    if (file_record->size > 0) {
        file_record->buffer = *next_buffer;
        x2_dataFileLoadNB(path, file_record->buffer);
        *next_buffer += file_record->size;
    } else {
        file_record->buffer = 0;
    }
    return file_record->size;
}

extern const char *x2_dataBatDatPath;

void x2_dataBatDatLoad(void) {
    x2_dataFileLoad(x2_release_is_japanese() ? "yamamoto\\batdat.bin" : x2_dataBatDatPath, &batDat);
}

extern const char *x2_dataThinkPath;
extern const char *x2_dataThinkJpPath;

void x2_dataThinkScriptLoad(int index) {
    void *buffer;
    int size;

    sprintf(dataPathBuf, "%s%03d.sb", x2_dataThinkPath, index);
    buffer = x2_ov01HeapAlloc(DATA_THINK_BUF_SIZE);
    x2_gameLinks.resBuffer = buffer;
    x2_dataFileLoad(dataPathBuf, x2_ov01ScriptKeyGet());
    dataThinkRecord.buffer = buffer;
    dataThinkRecord.size = DATA_THINK_BUF_SIZE;
    if (x2_release_is_japanese()) {
        x2_gameLinks.imageEnd = 0;
        return;
    }
    size = (x2_xglCdGetFileSize(dataPathBuf) + (DATA_CD_SECTOR_SIZE - 1)) / DATA_CD_SECTOR_SIZE * DATA_CD_SECTOR_SIZE;
    sprintf(dataPathBuf, "%s%03d.sbl", x2_dataThinkJpPath, index);
    x2_dataFileLoad(dataPathBuf, (char *)x2_ov01ScriptKeyGet() + size);
    x2_gameLinks.imageEnd = (struct SbImageHeader *)((char *)x2_ov01ScriptKeyGet() + size);
}

extern const char *x2_dataStatPath;

void x2_dataStatFileLoad(void) {
    x2_dataFileBufLoad(&dataStatRecord, x2_dataStatPath, DATA_STAT_BUF_SIZE);
}

extern const char *x2_dataFacePath;

void x2_dataFaceFileLoad(void) {
    char *face_handle;

    face_handle = (char *)(uintptr_t)x2_ov01LookupNonHeap(0x30041);
    if (face_handle != 0) {
        dataFaceHandle = face_handle;
        return;
    }
    x2_dataFileBufLoad(&dataFaceRecord, x2_dataFacePath, DATA_FACE_BUF_SIZE);
}

extern const char *x2_dataBattleSeName;
extern const char *x2_dataVoiceDirPath;
extern const char *x2_dataVsfExt;
extern const char *x2_dataPrjExt;

void x2_dataBattleSeLoad(void) {
    strcpy(dataPathBuf, x2_dataVoiceDirPath);
    strcat(dataPathBuf, x2_dataBattleSeName);
    strcat(dataPathBuf, x2_dataPrjExt);
    x2_dataFileBufLoad(&dataBattleSeRecords.prj, dataPathBuf, DATA_BATTLE_SE_PRJ_SIZE);
    strcpy(dataPathBuf, x2_dataVoiceDirPath);
    strcat(dataPathBuf, x2_dataBattleSeName);
    strcat(dataPathBuf, x2_dataVsfExt);
    x2_dataFileBufLoad(&dataBattleSeRecords.vsf, dataPathBuf, DATA_BATTLE_SE_VSF_SIZE);
}

/* Uploads the battle SE files to sound bank 2, then frees their buffers. */
/* Uploads the battle sound effect bank (slot 2) to the sound driver, then frees its two EE buffers. */
void x2_dataBattleSeUpload(void) {
    x2_seBankLoadMemory(2, dataBattleSeRecords.vsf.buffer, dataBattleSeRecords.prj.buffer, 0);
    x2_ov01HeapFree(dataBattleSeRecords.prj.buffer);
    x2_ov01HeapFree(dataBattleSeRecords.vsf.buffer);
}

void x2_dataCdArenaOpen(void) {
    void *arena_buffer;

    arena_buffer = x2_ov01HeapAlloc(DATA_ARENA_SIZE);
    x2_xglCdArenaOpen(arena_buffer, DATA_ARENA_SIZE);
}

extern const char *x2_dataPxyExt;
extern const char *x2_dataTxyExt;
extern const char *x2_dataXhrExt;
extern const char *x2_dataEpfExt;

int x2_dataModelFilesLoad(struct DataSlot *table, const char *name, int index, int pass) {
    int total;

    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataEpfExt);
    total = x2_dataFileSlotLoad(&table->models[index].epf, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataXhrExt);
    total += x2_dataFileSlotLoad(&table->models[index].xhr, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataTxyExt);
    total += x2_dataFileSlotLoad(&table->models[index].txy, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataPxyExt);
    return total + x2_dataFileSlotLoad(&table->models[index].pxy, dataPathBuf, &table->head.next_buffer, pass);
}

extern const char *x2_dataMotDirPath;
extern const char *x2_dataXapExt;

int x2_dataMotFileLoad(struct DataSlot *table, const char *name, int index, int pass) {
    struct DataSlot **table_ref = &table;
    strcpy(dataPathBuf, x2_dataMotDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataXapExt);
    return x2_dataFileSlotLoad(&(*table_ref)->motions[index].file, dataPathBuf, &(*table_ref)->head.next_buffer, pass);
}

int x2_dataVoiceFilesLoad(struct DataSlot *slot, const char *name, int pass) {
    char *voice_buffer;
    int prj_loaded;

    voice_buffer = 0;
    if (pass == 1) {
        voice_buffer = x2_ov01HeapAlloc(slot->voice_files.prj.size + slot->voice_files.vsf.size);
    }
    strcpy(dataPathBuf, x2_dataVoiceDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataPrjExt);
    prj_loaded = x2_dataFileSlotLoad(&slot->voice_files.prj, dataPathBuf, &voice_buffer, pass);
    strcpy(dataPathBuf, x2_dataVoiceDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataVsfExt);
    return prj_loaded + x2_dataFileSlotLoad(&slot->voice_files.vsf, dataPathBuf, &voice_buffer, pass);
}

/* Uploads the slot's voice bank to the sound driver (seBankLoadMemory), marks its handle present and frees the .prj
 * buffer. */

/* Uploads the slot's voice bank to the sound driver: the bank slot is the handle, the start address its
 * handle address. Then it sets the handle's state word and frees the PRJ buffer. */
void x2_dataSlotVoiceUpload(struct DataSlot *slot) {
    int handle_address;

    handle_address = x2_handleAddressGet(slot->handle);
    x2_seBankLoadMemory(slot->handle, slot->voice_files.vsf.buffer, slot->voice_files.prj.buffer, handle_address);
    x2_handleStateSet(slot->handle);
    x2_ov01HeapFree(slot->voice_files.prj.buffer);
}

extern const char *x2_dataMapDirPath;

int x2_dataMapFileLoad(struct DataStreamEntry *table, const char *name, int index, int pass) {
    struct DataMapFiles *files;
    int first_loaded;

    strcpy(dataPathBuf, x2_dataMapDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataPxyExt);
    files = &table->maps[index];
    first_loaded = x2_dataFileSlotLoad(&files->pxy, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, x2_dataMapDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataTxyExt);
    return first_loaded + x2_dataFileSlotLoad(&files->txy, dataPathBuf, &table->head.next_buffer, pass);
}

int x2_dataEntryFilesLoad(struct DataEntry *table, const char *name, int index, int pass) {
    int total;

    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataEpfExt);
    total = x2_dataFileSlotLoad(&(&table->model)[index].epf, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataXhrExt);
    total += x2_dataFileSlotLoad(&(&table->model)[index].xhr, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataTxyExt);
    total += x2_dataFileSlotLoad(&(&table->model)[index].txy, dataPathBuf, &table->head.next_buffer, pass);
    strcpy(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataPxyExt);
    return total + x2_dataFileSlotLoad(&(&table->model)[index].pxy, dataPathBuf, &table->head.next_buffer, pass);
}

void x2_dataMotSlotLoad(struct DataEntry *table, const char *name, int index, int pass) {
    struct DataEntry **table_ref = &table;
    strcpy(dataPathBuf, x2_dataMotDirPath);
    strcat(dataPathBuf, name);
    strcat(dataPathBuf, x2_dataXapExt);
    x2_dataFileSlotLoad(&(*table_ref)->motions[index], dataPathBuf, &(*table_ref)->head.next_buffer, pass);
}

int x2_dataEntryVoiceLoad(struct DataEntry *entry, const char *table_value, int which) {
    return 0;
}

struct DataSlot *x2_dataSlotFind(int id) {
    int i;

    for (i = 0; i < DATA_SLOT_COUNT; i++) {
        if (dataSlotPool[i].id == id) {
            return &dataSlotPool[i];
        }
    }
    return 0;
}

struct DataSlot *x2_dataUnitFileGet(int id) {
    struct DataSlot *slot;
    int first;
    int limit;
    int i;

    slot = x2_dataSlotFind(id);
    if (slot != 0) {
        return slot;
    }
    if ((unsigned int)(id - DATA_BATTLE_ID_COUNT) >= DATA_OTHER_ID_COUNT) {
        first = 0;
        limit = 8;
    } else {
        first = 8;
        limit = DATA_SLOT_COUNT;
    }
    i = first;
    while (i < limit) {
        if (dataSlotPool[i].id == 0) {
            slot = &dataSlotPool[i];
            slot->id = id;
            slot->head.next_buffer = 0;
            slot->head.base.buffer = 0;
            break;
        }
        i++;
    }
    return slot;
}

int x2_dataSlotRelease(int id) {
    struct DataSlot *slot;

    slot = x2_dataSlotFind(id);
    if (slot == 0) {
        return 0;
    }
    memset(slot, 0, sizeof(*slot));
    slot->id = 0;
    return 1;
}

int x2_dataSlotFlagSet(int id) {
    struct DataSlot *slot;
    Ov01HeapBlock *block;

    slot = x2_dataSlotFind(id);
    if (slot == 0 || slot->head.base.buffer == 0) {
        return 0;
    }
    block = x2_ov01HeapBlockOf(slot->head.base.buffer);
    block->flags |= 2;
    return 1;
}

int x2_dataSlotFlagClear(int id) {
    struct DataSlot *slot;
    Ov01HeapBlock *block;

    slot = x2_dataSlotFind(id);
    if (slot == 0 || slot->head.base.buffer == 0) {
        return 0;
    }
    block = x2_ov01HeapBlockOf(slot->head.base.buffer);
    block->flags &= ~2;
    return 1;
}

int x2_dataSlotReclaim(int min_size) {
    Ov01HeapBlock *block;
    int i;

    for (i = 0; i < DATA_SLOT_COUNT; i++) {
        if (dataSlotPool[i].id != 0 && dataSlotPool[i].head.base.buffer != 0) {
            block = x2_ov01HeapBlockOf(dataSlotPool[i].head.base.buffer);
            if ((block->flags & 3) == 1) {
                block = x2_ov01HeapBlockOf(dataSlotPool[i].head.base.buffer);
                if (block->size >= min_size) {
                    x2_ov01HeapFree(dataSlotPool[i].head.base.buffer);
                    memset(&dataSlotPool[i], 0, sizeof(dataSlotPool[i]));
                    dataSlotPool[i].id = 0;
                    return 1;
                }
            }
        }
    }
    return 0;
}

struct DataSlot *x2_dataUnitFileLoad(int id) {
    struct DataSlot *slot;
    int index;
    int size;
    int heap_size;
    int file_id;
    int model_id;

    slot = x2_dataUnitFileGet(id);
    if (slot == 0) {
        return 0;
    }
    if (slot->head.next_buffer == 0) {
        if ((unsigned int)(id - DATA_BATTLE_ID_COUNT) >= DATA_OTHER_ID_COUNT) {
            heap_size = ((unsigned int)(id - 11) < 5) ? DATA_UNIT_HEAP_LARGE : DATA_UNIT_HEAP_SIZE;
            file_id = x2_unitFileIdGet(id);
            if (x2_ov01LookupNonHeap(file_id) != 0) {
                heap_size -= DATA_UNIT_HEAP_CACHED_PART;
            }
            slot->head.next_buffer = x2_ov01HeapAlloc(heap_size);
            slot->head.base.buffer = slot->head.next_buffer;
            if (slot->head.next_buffer == 0) {
                x2_dataSlotReclaim(heap_size);
                slot->head.next_buffer = x2_ov01HeapAlloc(heap_size);
                slot->head.base.buffer = slot->head.next_buffer;
            }
        }
    }
    if (id < DATA_BATTLE_ID_COUNT) {
        x2_dataSlotFlagSet(id);
    }
    size = x2_dataUnitFileIdLoad(slot, id, 0);
    size += x2_dataMotSetLoad(slot, id, 0);
    index = 0;
    while (index < 3) {
        model_id = 0;
        if (id < DATA_BATTLE_ID_COUNT) {
            model_id = x2_battleSlotGet(id)->pairFirst[index];
        }
        if (model_id != 0) {
            index++;
            size += x2_dataModelLoad(slot, model_id, index);
            size += x2_dataModelMotLoad(slot, model_id, index);
        } else {
            index++;
        }
    }
    x2_dataVoiceSetLoad(slot, id);
    if ((((unsigned int)(id - 11) >= 130) && (size > DATA_UNIT_HEAP_SIZE)) ||
        ((id < DATA_BATTLE_ID_COUNT) && (size > DATA_UNIT_HEAP_LARGE))) {
        for (;;) {
        }
    }
    return slot;
}

/* Loads the model files of a unit into model index of its slot; a resident set of the files (four buffer
 * addresses) is used without loading. */
int x2_dataUnitFileIdLoad(struct DataSlot *slot, int key, int index) {
    int file_id;
    struct DataModelFiles *files;
    struct DataFileRecord *record;
    char **cached_files;
    int total;
    void *heap_block;

    file_id = x2_unitFileIdGet(key);
    files = &slot->models[index];
    record = &files->pxy;
    if (file_id == record->loaded_index) {
        return 0;
    }
    cached_files = (char **)(uintptr_t)x2_ov01LookupNonHeap(file_id);
    if (cached_files != 0) {
        record->loaded_index = file_id;
        files->pxy.buffer = cached_files[0];
        files->txy.buffer = cached_files[1];
        files->xhr.buffer = cached_files[2];
        files->epf.buffer = cached_files[3];
        return 0;
    }
    x2_xglCdBuildFileName(dataEntryPathBuf, file_id);
    record->loaded_index = file_id;
    total = x2_dataModelFilesLoad(slot, dataEntryPathBuf, index, 0);
    if ((unsigned int)(key - DATA_BATTLE_ID_COUNT) < DATA_OTHER_ID_COUNT) {
        heap_block = x2_ov01HeapAlloc(total);
        slot->head.next_buffer = heap_block;
        slot->head.base.buffer = heap_block;
    }
    return x2_dataModelFilesLoad(slot, dataEntryPathBuf, index, 1);
}

const char *x2_dataMotNameGet(int table_index);

int x2_dataMotSetLoad(struct DataSlot *slot, int id, int index) {
    struct DataFileRecord *record;
    const char *name;
    int name_index;
    int total_size;
    void *heap_block;

    if (id >= DATA_ID_COUNT) {
        return 0;
    }
    name_index = x2_dataMotNameIndexGet(id);
    record = &slot->motions[index].file;
    if (name_index == record->loaded_index) {
        return 0;
    }
    name = x2_dataMotNameGet(name_index);
    record->loaded_index = name_index;
    total_size = x2_dataMotFileLoad(slot, name, index, 0);
    if ((unsigned int)(id - DATA_BATTLE_ID_COUNT) < DATA_OTHER_ID_COUNT) {
        heap_block = x2_ov01HeapAlloc(total_size);
        slot->head.next_buffer = heap_block;
        slot->head.base.buffer = heap_block;
    }
    return x2_dataMotFileLoad(slot, name, index, 1);
}

const char *x2_dataVoiceNameGet(int index);

int x2_dataVoiceSetLoad(struct DataSlot *slot, int index) {
    int voice;
    const char *name;

    if (index >= DATA_ID_COUNT) {
        return 0;
    }
    voice = x2_dataVoiceNameIndexGet(index);
    if (voice == slot->voice_files.prj.loaded_index) {
        return 0;
    }
    name = x2_dataVoiceNameGet(voice);
    slot->voice_files.prj.loaded_index = voice;
    slot->handle = x2_handleAlloc(index >= DATA_BATTLE_ID_COUNT, x2_dataVoiceFilesLoad(slot, name, 0));
    return x2_dataVoiceFilesLoad(slot, name, 1);
}

void x2_dataSlotVoiceReset(int id) {
    struct DataSlot *slot;

    slot = x2_dataSlotFind(id);
    if (slot != 0) {
        memset(&slot->voice_files, 0, sizeof(slot->voice_files));
        slot->handle = 0;
    }
}

extern const char *x2_dataModelDirPath;
const char *x2_dataModelNameGet(int table_index);

/* Loads the files of an extra model into model index of the slot, like dataUnitFileIdLoad. */
int x2_dataModelLoad(struct DataSlot *slot, int id, int index) {
    struct DataModelFiles *files;
    struct DataFileRecord *record;
    char **cached_files;
    const char *name;

    files = &slot->models[index];
    record = &files->pxy;
    if (id == record->loaded_index) {
        return 0;
    }
    cached_files = (char **)(uintptr_t)x2_ov01LookupNonHeap(x2_dataModelKeyGet(id));
    if (cached_files != 0) {
        record->loaded_index = id;
        files->pxy.buffer = cached_files[0];
        files->txy.buffer = cached_files[1];
        files->xhr.buffer = cached_files[2];
        files->epf.buffer = cached_files[3];
        return 0;
    }
    name = x2_dataModelNameGet(id);
    if (name == 0) {
        return 0;
    }
    strcpy(dataEntryPathBuf, x2_dataModelDirPath);
    strcat(dataEntryPathBuf, name);
    record->loaded_index = id;
    x2_dataModelFilesLoad(slot, dataEntryPathBuf, index, 0);
    return x2_dataModelFilesLoad(slot, dataEntryPathBuf, index, 1);
}

int x2_dataModelMotLoad(struct DataSlot *slot, int model_id, int index) {
    struct DataFileRecord *record;
    const char *name;
    int name_index;

    record = &slot->motions[index].file;
    name_index = model_id + 143;
    if (name_index == record->loaded_index) {
        return 0;
    }
    name = x2_dataMotNameGet(name_index);
    if (name == 0) {
        return 0;
    }
    record->loaded_index = name_index;
    x2_dataMotFileLoad(slot, name, index, 0);
    return x2_dataMotFileLoad(slot, name, index, 1);
}

struct SlotKeySource {
    unsigned char unmodeled_00[0x1E];
    short key;
};

int x2_unitEffectFilesSetup(int key) {
    struct SlotKeySource *source;

    if (key >= DATA_ID_COUNT) {
        return 1;
    }
    if (key < DATA_BATTLE_ID_COUNT) {
        source = x2_batUnitRecordGet(key);
        x2_sefSetupPlayer(source->key);
        return 1;
    }
    source = x2_batUnitRecordGet(key);
    x2_sefSetupEnemy(source->key);
    return 1;
}

struct DataStreamEntry *x2_dataStreamFind(int key) {
    int i;

    for (i = 0; i < DATA_STREAM_COUNT; i++) {
        if (dataStreamPool[i].key == key) {
            return &dataStreamPool[i];
        }
    }
    return 0;
}

struct DataStreamEntry *x2_dataStreamAcquire(int key) {
    struct DataStreamEntry *entry;
    int i;

    entry = x2_dataStreamFind(key);
    if (entry != 0) {
        return entry;
    }
    for (i = 0; i < DATA_STREAM_COUNT; i++) {
        if (dataStreamPool[i].key == 0) {
            entry = &dataStreamPool[i];
            entry->key = key;
            entry->head.next_buffer = 0;
            entry->head.base.buffer = 0;
            break;
        }
    }
    return entry;
}

int x2_dataStreamRelease(int key) {
    if (x2_dataStreamFind(key) != 0) {
        return 0;
    }
    /* The original cleared 0x24 bytes at address 0 of its memory here, which no stream record is: there is
     * nothing to clear. */
    return 1;
}

int x2_dataMapSetLoad(struct DataStreamEntry *buffer, int mapNumber, int index);
const char *x2_dataMapNameGet(int table_index);

struct DataStreamEntry *x2_dataStreamOpen(int mapNumber, int small_buffer) {
    struct DataStreamEntry *buffer;
    int buffer_size;

    /* The original passed no key here: the argument register still held the map number, so that is the key. */
    buffer = x2_dataStreamAcquire(mapNumber);
    if (buffer == 0) {
        return buffer;
    }
    buffer_size = DATA_STREAM_SIZE;
    if (small_buffer != 0) {
        buffer_size = DATA_STREAM_SMALL_SIZE;
    }
    if (buffer->head.next_buffer == 0) {
        buffer->head.next_buffer = x2_ov01HeapAlloc(buffer_size);
        buffer->head.base.buffer = buffer->head.next_buffer;
    }
    if (buffer_size < x2_dataMapSetLoad(buffer, mapNumber, 0)) {
        while (1) {
        }
    }
    return buffer;
}

int x2_dataMapSetLoad(struct DataStreamEntry *buffer, int mapNumber, int index) {
    struct DataMapFiles *maps;
    int *entry;
    const char *name;

    maps = buffer->maps;
    entry = &maps[index].pxy.loaded_index;
    if (mapNumber == *entry) {
        return 0;
    }
    name = x2_dataMapNameGet(mapNumber);
    *entry = mapNumber;
    x2_dataMapFileLoad(buffer, name, index, 0);
    return x2_dataMapFileLoad(buffer, name, index, 1);
}

struct DataEntry *x2_dataEntryBlockGet(void) {
    return &dataEntryBlock;
}

/* The heap block of the entry block (dataEntryBlockReset keeps it and makes it the read cursor). */
#define dataFileBufBase (dataEntryBlock.head.base.buffer)

void x2_dataFileBufAlloc(void) {
    dataFileBufBase = x2_ov01HeapAlloc(DATA_FILE_BUF_SIZE);
}

/* Clears the entry block but keeps its heap block, which becomes its read cursor again. Returns 0 (the original
 * returned no value). */
int x2_dataEntryBlockReset(void) {
    struct DataEntry *block;
    char *preserved;

    block = &dataEntryBlock;
    preserved = block->head.base.buffer;
    memset(block, 0, sizeof(dataEntryBlock));
    block->head.base.buffer = preserved;
    block->head.next_buffer = preserved;
    return 0;
}

struct DataEntry *x2_dataModelEntryLoad(int table_index) {
    struct DataEntry *entry;
    const char *table_text;

    entry = x2_dataEntryBlockGet();
    strcpy(dataEntryPathBuf, x2_dataModelDirPath);
    table_text = x2_dataModelNameGet(table_index);
    strcat(dataEntryPathBuf, table_text);
    entry->model.pxy.loaded_index = table_index;
    x2_dataEntryFilesLoad(entry, dataEntryPathBuf, 0, 0);
    x2_dataEntryFilesLoad(entry, dataEntryPathBuf, 0, 1);
    return entry;
}

struct DataEntry *x2_dataMotEntryLoad(int table_index, int index, int suffix_index) {
    char *suffix[2] = {"_a", "_b"};
    struct DataEntry *table;
    const char *name;
    int *slot;

    table = x2_dataEntryBlockGet();
    name = x2_dataMotNameGet(table_index);
    if (199 <= table_index && table_index < 215) {
        strcpy(dataEntryPathBuf, name);
        strcat(dataEntryPathBuf, suffix[suffix_index]);
        name = dataEntryPathBuf;
    }
    table->motions[index].loaded_index = table_index;
    x2_dataMotSlotLoad(table, name, index, 0);
    x2_dataMotSlotLoad(table, name, index, 1);
    return table;
}

struct DataEntry *x2_dataVoiceEntryLoad(int table_index) {
    struct DataEntry *entry;
    const char *table_value;

    entry = x2_dataEntryBlockGet();
    table_value = x2_dataVoiceNameGet(table_index);
    entry->alt_index = table_index;
    x2_dataEntryVoiceLoad(entry, table_value, 0);
    x2_dataEntryVoiceLoad(entry, table_value, 1);
    return entry;
}

extern const char *x2_dataModelNameTbl[];

const char *x2_dataModelNameGet(int table_index) {
    const char *text;

    text = x2_dataModelNameTbl[table_index];
    if (text != 0) {
        return text;
    }
    return "";
}

extern const char *x2_dataMotNameTbl[];

const char *x2_dataMotNameGet(int table_index) {
    const char *text;

    text = x2_dataMotNameTbl[table_index];
    if (text != 0) {
        return text;
    }
    return "";
}

extern const char *x2_dataVoiceNameTbl[];

/* Units without voice files have no name in the table. The original appended whatever its memory held at address 0 to
 * the path, which names no file; the empty name names none either (as in the getters of the model, motion and map
 * names). */
const char *x2_dataVoiceNameGet(int index) {
    const char *text;

    text = x2_dataVoiceNameTbl[index];
    if (text != 0) {
        return text;
    }
    return "";
}

extern const char *x2_dataMapNameTbl[];

const char *x2_dataMapNameGet(int table_index) {
    const char *text;

    text = x2_dataMapNameTbl[table_index];
    if (text != 0) {
        return text;
    }
    return "";
}

extern const char *x2_dataBattleDirPath;
extern const char *x2_battleCodePathNames[];
extern const char *x2_battleSpecialPathNames[];

char *x2_dataBattleCodePathGet(BattleUnit *object, int code) {
    int kind;
    int sp_index;
    int flags;

    if ((unsigned int)(code - 44) < 27) {
        if ((unsigned int)(code - 44) < 7) {
            kind = code - 44;
        } else if ((unsigned int)(code - 54) < 7) {
            kind = code - 47;
        } else if ((unsigned int)(code - 64) < 7) {
            kind = code - 50;
        } else {
            return 0;
        }
        strcpy(dataPathBuf, x2_dataBattleDirPath);
        sp_index = object->stats->linkedSlots[1] - 1;
        if (sp_index >= 0) {
            flags = x2_xglFlagsGet(401, 8);
            if (flags < 10 && code == 64) {
                strcat(dataPathBuf, x2_pcr05Sp01Name);
                return dataPathBuf;
            }
            if (flags < 10 && code == 67) {
                strcat(dataPathBuf, x2_pcr05Sp04Name);
                return dataPathBuf;
            }
            strcat(dataPathBuf, x2_battleSpecialPathNames[kind * 7 + sp_index]);
            return dataPathBuf;
        }
        return 0;
    }
    if ((unsigned int)(code - 71) < 10) {
        kind = code - 50;
    } else if ((unsigned int)(code - 81) < 16) {
        kind = code - 50;
    } else if ((unsigned int)(code - 631) < 40) {
        kind = code - 584;
    } else if (code >= 671) {
        kind = code - 584;
    } else {
        return 0;
    }
    strcpy(dataPathBuf, x2_dataBattleDirPath);
    strcat(dataPathBuf, x2_battleCodePathNames[kind]);
    return dataPathBuf;
}

extern const char *x2_dataBattleActionNameTbl[];
char *x2_dataBattleRandomPathGet(int kind, int mode);

char *x2_dataBattleActionPathGet(int kind, int mode) {
    const char *action_name;
    int mode_in_range;

    if ((unsigned int)(kind - 1) >= 10) {
        return 0;
    }
    mode_in_range = mode < 8;
    if (!mode_in_range) {
        return 0;
    }
    if ((unsigned int)(mode - 6) < 2) {
        action_name = x2_dataBattleRandomPathGet(kind, mode);
    } else {
        action_name = x2_dataBattleActionNameTbl[kind * 8 + mode];
    }
    strcpy(dataPathBuf, x2_dataBattleDirPath);
    strcat(dataPathBuf, action_name);
    return dataPathBuf;
}

struct BattleNameSet {
    const char *dir;
    int code[11];
};

extern struct BattleNameSet x2_dataBattleBstSets[];
extern struct BattleNameSet x2_dataBattleBedSets[];
int x2_battleCodeMatches(int kind, int code);

char *x2_dataBattleRandomPathGet(int kind, int mode) {
    struct BattleNameSet *name_set;
    int pick[11];
    char number_text[16];
    int i;
    int count;

    if (mode == 6) {
        name_set = x2_dataBattleBstSets + (kind - 1);
    } else {
        name_set = x2_dataBattleBedSets + (kind - 1);
    }
    count = 0;
    for (i = 10; i >= 0; i--) {
        if (x2_battleCodeMatches(kind, name_set->code[i]) == 0) {
            continue;
        }
        if (name_set->code[i] >= 6) {
            pick[0] = i + 1;
            count = 1;
            break;
        }
        pick[count++] = i + 1;
    }
    count = pick[x2_rnd(count - 1)];
    strcpy(dataEntryPathBuf, name_set->dir);
    sprintf(number_text, "%d", count);
    strcat(dataEntryPathBuf, number_text);
    return dataEntryPathBuf;
}

static inline BattleUnit *unitSlotAt(BattleUnit **table, int byteOffset) {
    return *(BattleUnit **)((char *)table + byteOffset);
}

int x2_battleCodeMatches(int kind, int code) {
    BattleUnit **units;
    int count;
    int i;
    int hit;
    int slotOffset;
    int unitKind;

    switch (code) {
    case 0: return 0;
    case 1: return 1;
    case 2:
    case 3:
    case 4:
    case 5:
        count = x2_unitTblGet(0, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];
            if (unit == 0) {
                continue;
            }
            unitKind = unit->stats->key;
            if (unitKind == 2 && code == 2) {
                return 1;
            }
            if (unitKind == 4 && code == 3) {
                return 1;
            }
            if (unitKind == 6 && code == 4) {
                return 1;
            }
            if (unitKind == 3 && code == 5) {
                return 1;
            }
        }
        return 0;
    case 6:
        count = x2_unitTblGet(1, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];

            if (unit == 0) {
                continue;
            }
            if ((unit->stats->flags & 3) == 1) {
                return 1;
            }
        }
        return 0;
    case 7:
    case 8:
        count = x2_unitTblGet(1, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];
            if (unit == 0) {
                continue;
            }
            unitKind = unit->stats->key;
            if ((unsigned int)(unitKind - 110) < 31) {
                if (code != 8) {
                    return 1;
                }
                if (x2_ov01RollPercent(50) == 0) {
                    return 1;
                }
            }
        }
        return 0;
    case 9:
    case 10:
    case 11:
        count = x2_unitTblGet(1, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];
            if (unit == 0) {
                continue;
            }
            unitKind = unit->stats->key;
            if (code == 9 && (unitKind == 110 || unitKind == 122)) {
                return 1;
            }
            if (code == 10 && unitKind == 126) {
                return 1;
            }
            if (code == 11 && (unitKind == 115 || unitKind == 127)) {
                return 1;
            }
        }
        return 0;
    case 12:
    case 13:
    case 14:
        count = x2_unitTblGet(0, &units);
        i = 0;
        if (count > 0) {
            int sameKindCode = 12;
            int otherKindCode = 13;
            int fixedKindCode = 14;
            int fixedKind = 3;

            slotOffset = 0;
            do {
                if (unitSlotAt(units, slotOffset) != 0) {
                    if (code == sameKindCode && unitSlotAt(units, slotOffset)->stats->key == kind &&
                        x2_partyUnitHpLow(unitSlotAt(units, slotOffset))) {
                        return 1;
                    }
                    if (code == otherKindCode && unitSlotAt(units, slotOffset)->stats->key != kind &&
                        x2_partyUnitHpLow(unitSlotAt(units, slotOffset))) {
                        return 1;
                    }
                    if (code == fixedKindCode && unitSlotAt(units, slotOffset)->stats->key == fixedKind &&
                        x2_partyUnitHpLow(unitSlotAt(units, slotOffset))) {
                        return 1;
                    }
                }
                i++;
                slotOffset += sizeof(BattleUnit *);
            } while (i < count);
        }
        return 0;
    case 15:
        count = x2_unitTblGet(1, &units);
        hit = 0;
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];

            if (unit == 0) {
                continue;
            }
            if ((unit->stats->flags & 3) == 1) {
                hit = 1;
                break;
            }
        }
        if (hit == 0) {
            return 0;
        }
        count = x2_unitTblGet(0, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];

            if (unit == 0) {
                continue;
            }
            if (unit->stats->key == 2) {
                return 1;
            }
        }
        return 0;
    case 16:
        count = x2_unitTblGet(1, &units);
        hit = 0;
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];
            if (unit == 0) {
                continue;
            }
            unitKind = unit->stats->key;
            if ((unsigned int)(unitKind - 110) < 31) {
                hit = 1;
                break;
            }
        }
        if (hit == 0) {
            return 0;
        }
        count = x2_unitTblGet(0, &units);
        for (i = 0; i < count; i++) {
            BattleUnit *unit = units[i];

            if (unit == 0) {
                continue;
            }
            if (unit->stats->key == 3) {
                return 1;
            }
        }
        return 0;
    case 17:
    case 18:
    case 19:
        if (code == 17 && x2_ov01RollPercent(20) != 0) {
            return 1;
        }
        if (code == 18 && x2_ov01RollPercent(15) != 0) {
            return 1;
        }
        if (code == 19 && x2_ov01RollPercent(5) != 0) {
            return 1;
        }
        return 0;
    default: return 0;
    }
}

/* Initialized overlay data of this file (the scaffold pieces of .data, address order). */
const char *x2_dataBatDatPath = x2_battleDataFilePath;

const char *x2_dataStatPath = x2_battleStatTexturePath;

const char *x2_dataFacePath = x2_faceAllMotionPath;

const char *x2_dataBattleSeName = x2_battleSeName;

const char *x2_dataThinkPath = x2_thinkFilePath;

const char *x2_dataThinkJpPath = x2_thinkJpFilePath;

const char *x2_dataModelDirPath = x2_modelDirPath;

const char *x2_dataPxyExt = x2_pxyExtensionName;

const char *x2_dataTxyExt = x2_txyExtensionName;

const char *x2_dataXhrExt = x2_xhrExtensionName;

const char *x2_dataEpfExt = x2_epfExtensionName;

const char *x2_dataMotDirPath = x2_motionDirPath;

const char *x2_dataXapExt = x2_xapExtensionName;

const char *x2_dataBattleDirPath = x2_battleDirPath;

const char *x2_dataVoiceDirPath = x2_battleVoiceDirPath;

const char *x2_dataVsfExt = x2_vsfExtensionName;

const char *x2_dataPrjExt = x2_prjExtensionName;

const char *x2_dataMapDirPath = x2_mapDirPath;

const char *x2_dataModelNameTbl[26] = {
    0,
    x2_charPcKosHw01Name,
    x2_charPcKosHw02Name,
    x2_charPcKosSw01Name,
    0,
    x2_charPcKosSw03Name,
    0,
    x2_charPcShBox01Name,
    x2_charPcJinSw01Name,
    x2_charPcJinSayaName,
    x2_charPcMmYm01Name,
    x2_charPcJrGun01bName,
    x2_charPcJrGun01bName,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_roboPcRoboPcr05Mg01Name,
    x2_roboPcRoboPcr05Sh01Name,
    x2_roboPcRoboPcr05Br01Name,
    0,
    0,
    0,
    0,
};

const char *x2_dataMotNameTbl[218] = {
    0,
    x2_chao00Name,
    x2_kosm00Name,
    x2_shio00Name,
    x2_jin00Name,
    x2_zigg00Name,
    x2_momo00Name,
    x2_jr00Name,
    0,
    0,
    0,
    x2_pcr02Name,
    x2_pcr03Name,
    x2_pcr05Name,
    0,
    0,
    x2_gno001Name,
    x2_gno002Name,
    x2_gno003Name,
    x2_gno004Name,
    x2_gno005Name,
    x2_gno006Name,
    x2_gno007Name,
    x2_gno008Name,
    x2_gno009Name,
    x2_gno010Name,
    x2_gno011Name,
    x2_gno012Name,
    x2_gno013Name,
    x2_gno014Name,
    x2_gno015Name,
    x2_gno016Name,
    x2_gno017Name,
    x2_gno018Name,
    x2_gno019Name,
    x2_cre001Name,
    x2_cre002Name,
    x2_cre003Name,
    x2_cre004Name,
    x2_cre005Name,
    x2_cre006Name,
    x2_cre007Name,
    x2_cre008Name,
    x2_cre009Name,
    x2_cre010Name,
    x2_cre011Name,
    x2_cre012Name,
    x2_cre013Name,
    x2_cre014Name,
    x2_cre015Name,
    x2_cre016Name,
    x2_cre017Name,
    x2_cre018Name,
    x2_uma001Name,
    x2_uma002Name,
    x2_uma003Name,
    x2_uma004Name,
    x2_uma005Name,
    x2_uma006Name,
    x2_uma007Name,
    x2_uma008Name,
    x2_uma009Name,
    x2_uma010Name,
    x2_uma011Name,
    x2_uma012Name,
    x2_uma013Name,
    x2_uro001Name,
    x2_uro002Name,
    x2_uro003Name,
    x2_uro004Name,
    x2_uro005Name,
    x2_uro006Name,
    x2_uro007Name,
    x2_uro008Name,
    x2_uro009Name,
    x2_uro010Name,
    x2_uro011Name,
    x2_uro012Name,
    x2_uro013Name,
    x2_uro014Name,
    x2_uro015Name,
    x2_uso001Name,
    x2_uso002Name,
    x2_uso003Name,
    x2_uso004Name,
    x2_uso005Name,
    x2_uso006Name,
    x2_uso007Name,
    x2_uso008Name,
    x2_uso009Name,
    x2_uso010Name,
    x2_uso011Name,
    x2_uso012Name,
    x2_vma001Name,
    x2_vma002Name,
    x2_vma003Name,
    x2_uso001Name,
    x2_uso002Name,
    x2_uma002Name,
    x2_cre005Name,
    x2_uma005Name,
    x2_uso005Name,
    x2_uso006Name,
    x2_uso007Name,
    x2_uma006Name,
    x2_uma012Name,
    x2_mon001Name,
    x2_mon002Name,
    x2_mon003Name,
    x2_mon004Name,
    x2_bos001Name,
    x2_bos002Name,
    x2_bos003Name,
    x2_bos004Name,
    x2_bos005Name,
    x2_bos006Name,
    x2_bos007Name,
    x2_bos008Name,
    x2_bos009Name,
    x2_bos010Name,
    x2_bos011Name,
    x2_bos012Name,
    x2_bos013Name,
    x2_bos014Name,
    x2_bos015Name,
    x2_bos016Name,
    x2_bos017Name,
    x2_bos018Name,
    x2_bos019Name,
    x2_bos020Name,
    x2_bos021Name,
    x2_bos022Name,
    x2_bos023Name,
    x2_bos024Name,
    x2_bos025Name,
    x2_bos026Name,
    x2_bos027Name,
    x2_bos028Name,
    x2_bos029Name,
    x2_bos030Name,
    x2_bos031Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_shBox01Name,
    x2_jinSw01Name,
    x2_jinSayaName,
    x2_mmYm01Name,
    x2_jrGun01Name,
    x2_jrGun02Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_kosmSp01Name,
    x2_kosmSp02Name,
    x2_kosmSp03Name,
    x2_kosmSp04Name,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr02Sp01Name,
    x2_pcr02Sp02Name,
    x2_pcr02Sp03Name,
    x2_pcr02Sp04Name,
    x2_pcr02Sp05Name,
    x2_pcr02Sp06Name,
    x2_pcr02Sp07Name,
    x2_pcr03Sp01Name,
    x2_pcr03Sp02Name,
    x2_pcr03Sp03Name,
    x2_pcr03Sp04Name,
    x2_pcr03Sp05Name,
    x2_pcr03Sp06Name,
    x2_pcr03Sp07Name,
    x2_pcr05Sp01Name,
    x2_pcr05Sp02Name,
    x2_pcr05Sp03Name,
    x2_pcr05Sp04Name,
    x2_pcr05Sp05Name,
    x2_pcr05Sp06Name,
    x2_pcr05Sp07Name,
    x2_db01Name,
    x2_db02Name,
    x2_db03Name,
    x2_db04Name,
    x2_db05Name,
    x2_db06Name,
    x2_db07Name,
    x2_db08Name,
    x2_db09Name,
    x2_db10Name,
    x2_db11Name,
    x2_db12Name,
    x2_db13Name,
    x2_db14Name,
    x2_db15Name,
    x2_db16Name,
    x2_gattai01Name,
    x2_gattai02Name,
    x2_gattai03Name,
};

const char *x2_dataMapNameTbl[68] = {
    0,           x2_kmlB01Name,  x2_kmlB02Name,   x2_kmlB03Name,  x2_midB01Name,   x2_midB02Name,  x2_midB03Name,  x2_midB04Name,
    x2_mom1B01Name, x2_mom1B02Name, x2_mom1B03Name,  x2_mom2B01Name, x2_mom2B02Name,  x2_mom2B03Name, x2_sydB01Name,  x2_sydB02Name,
    x2_sydB03Name,  x2_spaB01Name,  x2_olmB01Name,   x2_olmB02Name,  x2_olmB03Name,   x2_olmB04Name,  x2_olmB05Name,  x2_suiB01Name,
    x2_suiB02Name,  x2_suiB03Name,  x2_ravB01Name,   x2_ravB02Name,  x2_ravB03Name,   x2_omgB01Name,  x2_omgB02Name,  x2_omgB03Name,
    x2_omgB04Name,  x2_exaB01Name,  x2_exaB02Name,   x2_exbB01Name,  x2_excB01Name,   x2_excB02Name,  x2_excB03Name,  x2_excB04Name,
    x2_excB05Name,  x2_excB06Name,  x2_e2KmlB04Name, x2_e2Mid06Name, x2_e2Mid09Name,  x2_e2Mil15Name, x2_mom1B04Name, x2_mom2B04Name,
    x2_e2Syd02Name, x2_e2Olm05Name, x2_e2Olm09Name,  x2_e2Olm15Name, x2_e2SuiB04Name, x2_ravB05Name,  x2_omgB06Name,  x2_e2Omg18Name,
    x2_omgB05Name,  x2_e2Jsy06Name, x2_exdB01Name,   x2_midB06Name,  x2_ravB04Name,   x2_excB07Name,  x2_excB08Name,  x2_excB09Name,
    x2_e2Eve27Name, x2_midB05Name,  x2_batleBgName,  x2_bspB01Name,
};

const char *x2_dataVoiceNameTbl[142] = {
    0,          x2_chaosName,  x2_kosmosName, x2_shionName,  x2_jinName,    x2_ziggyName,  x2_momoName,   x2_jrName,     0,
    0,          0,          x2_pcr02Name,  x2_pcr03Name,  x2_pcr05Name,  0,          0,          x2_gno001Name, x2_gno002Name,
    x2_gno003Name, x2_gno004Name, x2_gno005Name, x2_gno006Name, x2_gno007Name, x2_gno008Name, x2_gno009Name, x2_gno010Name, x2_gno011Name,
    x2_gno012Name, x2_gno013Name, x2_gno014Name, x2_gno015Name, x2_gno016Name, x2_gno017Name, x2_gno018Name, x2_gno019Name, x2_cre001Name,
    x2_cre002Name, x2_cre003Name, x2_cre004Name, x2_cre005Name, x2_cre006Name, x2_cre007Name, x2_cre008Name, x2_cre009Name, x2_cre010Name,
    x2_cre011Name, x2_cre012Name, x2_cre013Name, x2_cre014Name, x2_cre015Name, x2_cre016Name, x2_cre017Name, x2_cre018Name, x2_uma001Name,
    x2_uma002Name, x2_uma003Name, x2_uma004Name, x2_uma005Name, x2_uma006Name, x2_uma007Name, x2_uma008Name, x2_uma009Name, x2_uma010Name,
    x2_uma011Name, x2_uma012Name, x2_uma013Name, x2_uro001Name, x2_uro002Name, x2_uro003Name, x2_uro004Name, x2_uro005Name, x2_uro006Name,
    x2_uro007Name, x2_uro008Name, x2_uro009Name, x2_uro010Name, x2_uro011Name, x2_uro012Name, x2_uro013Name, x2_uro014Name, x2_uro015Name,
    x2_uso001Name, x2_uso002Name, x2_uso003Name, x2_uso004Name, x2_uso005Name, x2_uso006Name, x2_uso007Name, x2_uso008Name, x2_uso009Name,
    x2_uso010Name, x2_uso011Name, x2_uso012Name, x2_vma001Name, x2_vma002Name, x2_vma003Name, x2_uso001Name, x2_uso002Name, x2_uma002Name,
    x2_cre005Name, x2_uma005Name, x2_uso005Name, x2_uso006Name, x2_uso007Name, x2_uma006Name, x2_uma012Name, x2_mon001Name, x2_mon002Name,
    x2_mon003Name, x2_mon004Name, x2_bos001Name, x2_bos002Name, x2_bos003Name, x2_bos004Name, x2_bos005Name, x2_bos006Name, x2_bos007Name,
    x2_bos008Name, x2_bos009Name, x2_bos010Name, x2_bos011Name, x2_bos012Name, x2_bos013Name, x2_bos014Name, x2_bos015Name, x2_bos016Name,
    x2_bos017Name, x2_bos018Name, x2_bos019Name, x2_bos020Name, x2_bos021Name, x2_bos022Name, x2_bos023Name, x2_bos024Name, x2_bos025Name,
    x2_bos026Name, x2_bos027Name, x2_bos028Name, x2_bos029Name, x2_bos030Name, x2_bos031Name, 0,
};

const char *x2_battleCodePathNames[198] = {
    0,          0,          0,          0,           0,           0,           0,           0,          0,
    0,          0,          0,          0,           0,           0,           0,           0,          0,
    0,          0,          0,          x2_kosSp01Name, x2_kosSp02Name, x2_kosSp03Name, x2_kosSp04Name, 0,          0,
    0,          0,          0,          0,           x2_db01Name,    x2_db02Name,    x2_db03Name,    x2_db04Name,   x2_db05Name,
    x2_db06Name,   x2_db07Name,   x2_db08Name,   x2_db09Name,    x2_db10Name,    x2_db11Name,    x2_db12Name,    x2_db13Name,   x2_db14Name,
    x2_db15Name,   x2_db16Name,   x2_itm01Name,  x2_itm02Name,   x2_itm03Name,   x2_itm04Name,   x2_itm05Name,   x2_itm06Name,  x2_itm07Name,
    x2_itm08Name,  x2_itm09Name,  x2_itm10Name,  x2_itm11Name,   x2_itm12Name,   x2_itm13Name,   x2_itm14Name,   x2_itm15Name,  x2_itm16Name,
    x2_itm17Name,  x2_itm18Name,  x2_itm19Name,  x2_itm20Name,   x2_itm21Name,   x2_itm22Name,   x2_itm23Name,   x2_itm24Name,  x2_itm25Name,
    x2_itm26Name,  x2_itm27Name,  x2_itm28Name,  x2_itm29Name,   x2_itm30Name,   x2_itm31Name,   x2_itm32Name,   x2_itm33Name,  x2_itm34Name,
    x2_itm35Name,  x2_itm36Name,  x2_itm37Name,  x2_itm38Name,   x2_itm39Name,   x2_itm40Name,   x2_eth001Name,  x2_eth002Name, x2_eth003Name,
    x2_eth004Name, x2_eth005Name, x2_eth006Name, x2_eth007Name,  x2_eth008Name,  x2_eth009Name,  x2_eth010Name,  x2_eth011Name, x2_eth012Name,
    x2_eth013Name, x2_eth014Name, x2_eth015Name, x2_eth016Name,  x2_eth017Name,  x2_eth018Name,  x2_eth019Name,  x2_eth020Name, x2_eth021Name,
    x2_eth022Name, x2_eth023Name, x2_eth024Name, x2_eth025Name,  x2_eth026Name,  x2_eth027Name,  x2_eth028Name,  x2_eth029Name, x2_eth030Name,
    x2_eth031Name, x2_eth032Name, x2_eth033Name, x2_eth034Name,  x2_eth035Name,  x2_eth036Name,  x2_eth037Name,  x2_eth038Name, x2_eth039Name,
    x2_eth040Name, x2_eth041Name, x2_eth042Name, x2_eth043Name,  x2_eth044Name,  x2_eth045Name,  x2_eth046Name,  x2_eth047Name, x2_eth048Name,
    x2_eth049Name, x2_eth050Name, x2_eth051Name, x2_eth052Name,  x2_eth053Name,  x2_eth054Name,  x2_eth055Name,  x2_eth056Name, x2_eth057Name,
    x2_eth058Name, x2_eth059Name, x2_eth060Name, x2_eth061Name,  x2_eth062Name,  x2_eth063Name,  x2_eth064Name,  x2_eth065Name, x2_eth066Name,
    x2_eth067Name, x2_eth068Name, x2_eth069Name, x2_eth070Name,  x2_eth071Name,  x2_eth072Name,  x2_eth073Name,  x2_eth074Name, x2_eth075Name,
    x2_eth076Name, x2_eth077Name, x2_eth078Name, x2_eth079Name,  x2_eth080Name,  x2_eth081Name,  x2_eth082Name,  x2_eth083Name, x2_eth084Name,
    x2_eth085Name, x2_eth086Name, x2_eth087Name, x2_eth088Name,  x2_eth089Name,  x2_eth090Name,  x2_eth091Name,  x2_eth092Name, x2_eth093Name,
    x2_eth094Name, x2_eth095Name, x2_eth096Name, x2_eth097Name,  x2_eth098Name,  x2_eth099Name,  x2_eth100Name,  x2_eth101Name, x2_eth102Name,
    x2_eth103Name, x2_eth104Name, x2_eth105Name, x2_eth106Name,  x2_eth107Name,  x2_eth108Name,  x2_eth109Name,  x2_eth110Name, 0,
};

const char *x2_battleSpecialPathNames[140] = {
    x2_pcr02Sp013Name,
    0,
    x2_pcr02Sp011Name,
    x2_pcr02Sp012Name,
    x2_pcr02Sp014Name,
    0,
    0,
    0,
    0,
    x2_pcr02Sp021Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr02Sp032Name,
    0,
    0,
    0,
    x2_pcr02Sp043Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr02Sp054Name,
    0,
    0,
    0,
    0,
    x2_pcr02Sp061Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr02Sp072Name,
    0,
    0,
    0,
    x2_pcr03Sp013Name,
    0,
    x2_pcr03Sp011Name,
    x2_pcr03Sp012Name,
    x2_pcr03Sp014Name,
    0,
    0,
    0,
    0,
    x2_pcr03Sp021Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr03Sp032Name,
    0,
    0,
    0,
    x2_pcr03Sp043Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr03Sp054Name,
    0,
    0,
    x2_pcr03Sp063Name,
    0,
    x2_pcr03Sp061Name,
    x2_pcr03Sp062Name,
    x2_pcr03Sp064Name,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr03Sp074Name,
    0,
    0,
    x2_pcr05Sp013Name,
    0,
    x2_pcr05Sp011Name,
    x2_pcr05Sp012Name,
    x2_pcr05Sp014Name,
    0,
    0,
    0,
    0,
    x2_pcr05Sp021Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr05Sp032Name,
    0,
    0,
    0,
    x2_pcr05Sp043Name,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    x2_pcr05Sp054Name,
    0,
    0,
    x2_pcr05Sp063Name,
    0,
    x2_pcr05Sp061Name,
    0,
    0,
    0,
    0,
};

const char *x2_dataBattleActionNameTbl[64] = {
    0,           0,           0,           x2_pcr05Sp072Name, 0,           0,          0, 0,
    x2_choEth1Name, x2_choItm1Name, x2_choItm2Name, x2_choChgName,     x2_choDeadName, x2_choRecName, 0, 0,
    x2_kosEth1Name, x2_kosItm1Name, x2_kosItm2Name, x2_kosChgName,     x2_kosDeadName, x2_kosRecName, 0, 0,
    x2_sioEth1Name, x2_sioItm1Name, x2_sioItm2Name, x2_sioChgName,     x2_sioDeadName, x2_sioRecName, 0, 0,
    x2_jinEth1Name, x2_jinItm1Name, x2_jinItm2Name, x2_jinChgName,     x2_jinDeadName, x2_jinRecName, 0, 0,
    x2_zigEth1Name, x2_zigItm1Name, x2_zigItm2Name, x2_zigChgName,     x2_zigDeadName, x2_zigRecName, 0, 0,
    x2_momEth1Name, x2_momItm1Name, x2_momItm2Name, x2_momChgName,     x2_momDeadName, x2_momRecName, 0, 0,
    x2_jrEth1Name,  x2_jrItm1Name,  x2_jrItm2Name,  x2_jrChgName,      x2_jrDeadName,  x2_jrRecName,  0, 0,
};

struct BattleNameSet x2_dataBattleBstSets[7] = {
    {x2_choBstName, {1, 1, 1, 1, 6, 0, 0, 0, 0, 0, 0}},  {x2_kosBstName, {1, 5, 16, 6, 0, 0, 0, 0, 0, 0, 0}},
    {x2_sioBstName, {1, 1, 1, 1, 2, 3, 3, 3, 7, 8, 15}}, {x2_jinBstName, {1, 1, 1, 6, 7, 8, 9, 10, 0, 0, 0}},
    {x2_zigBstName, {1, 1, 1, 7, 0, 0, 0, 0, 0, 0, 0}},  {x2_momBstName, {1, 1, 1, 7, 0, 0, 0, 0, 0, 0, 0}},
    {x2_jrBstName, {1, 1, 4, 7, 11, 10, 0, 0, 0, 0, 0}}};

struct BattleNameSet x2_dataBattleBedSets[7] = {
    {x2_choBedName, {1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0}},   {x2_kosBedName, {1, 17, 18, 19, 17, 17, 12, 0, 0, 0, 0}},
    {x2_sioBedName, {1, 1, 1, 12, 13, 0, 0, 0, 0, 0, 0}}, {x2_jinBedName, {1, 1, 1, 1, 14, 0, 0, 0, 0, 0, 0}},
    {x2_zigBedName, {1, 1, 12, 1, 0, 0, 0, 0, 0, 0, 0}},  {x2_momBedName, {1, 1, 1, 12, 0, 0, 0, 0, 0, 0, 0}},
    {x2_jrBedName, {1, 1, 1, 1, 12, 0, 0, 0, 0, 0, 0}}};
