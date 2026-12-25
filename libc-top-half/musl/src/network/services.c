#include <signal.h>
#include <uthash.h>
#include "lock.h"
#include "libc.h"

#include "lookup.h"
#include "services.h"

/* The older family's services, by name: frozen with it, and the only ones it
 * knows. The Linux family reads /etc/services (lookup_serv.c, firebox#QMN) and
 * doesn't have this file. */
services_entry_t *services = NULL;
static services_entry_t static_services_entries[1001];
/* Set, under the lock, only once the whole table is built. */
static int services_ready;
#ifdef _REENTRANT
static volatile int services_lock[1];
#endif

/* On fork.c's lock list, before malloc's: building the table allocates. The
 * application signals are blocked while it is held, so that a handler that
 * forks does not wait for the thread it interrupted. */
#ifdef _REENTRANT
hidden volatile int *const __services_lockptr = services_lock;
#endif

static void services_lock_acquire(sigset_t *old, int *saved) {
  sigset_t app;
  sigfillset(&app);
  *saved = pthread_sigmask(SIG_BLOCK, &app, old) == 0;
  LOCK(services_lock);
}

static void services_lock_release(const sigset_t *old, int saved) {
  UNLOCK(services_lock);
  if (saved) pthread_sigmask(SIG_SETMASK, old, 0);
}

services_entry_t *get_entry(const char *name) {
  services_entry_t *out;
  HASH_FIND_STR(services, name, out);
  return out;
}

void add_entry(int idx, char *name, int svcs_len, const struct service *svc) {
  static_services_entries[idx].name = name;
  static_services_entries[idx].svcs = svc;
  static_services_entries[idx].len_svcs = svcs_len;
  HASH_ADD_STR(services, name, &static_services_entries[idx]);
}

void init_services(void) {
	sigset_t old;
	int saved;
	services_lock_acquire(&old, &saved);
	if (services_ready) {
		services_lock_release(&old, saved);
		return;
	}
	services = NULL;
	static const struct service svc_0[] = {
		{1, IPPROTO_TCP, SOCK_STREAM},
		{1, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(0, "tcpmux", 2, svc_0);
	static const struct service svc_1[] = {
		{2, IPPROTO_TCP, SOCK_STREAM},
		{2, IPPROTO_UDP, SOCK_DGRAM},
		{3, IPPROTO_TCP, SOCK_STREAM},
		{3, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(1, "compressnet", 4, svc_1);
	static const struct service svc_2[] = {
		{5, IPPROTO_TCP, SOCK_STREAM},
		{5, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(2, "rje", 2, svc_2);
	static const struct service svc_3[] = {
		{7, IPPROTO_TCP, SOCK_STREAM},
		{7, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(3, "echo", 2, svc_3);
	static const struct service svc_4[] = {
		{9, IPPROTO_TCP, SOCK_STREAM},
		{9, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(4, "discard", 2, svc_4);
	static const struct service svc_5[] = {
		{11, IPPROTO_TCP, SOCK_STREAM},
		{11, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(5, "systat", 2, svc_5);
	static const struct service svc_6[] = {
		{13, IPPROTO_TCP, SOCK_STREAM},
		{13, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(6, "daytime", 2, svc_6);
	static const struct service svc_7[] = {
		{17, IPPROTO_TCP, SOCK_STREAM},
		{17, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(7, "qotd", 2, svc_7);
	static const struct service svc_8[] = {
		{19, IPPROTO_TCP, SOCK_STREAM},
		{19, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(8, "chargen", 2, svc_8);
	static const struct service svc_9[] = {
		{20, IPPROTO_TCP, SOCK_STREAM},
		{20, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(9, "ftp-data", 2, svc_9);
	static const struct service svc_10[] = {
		{21, IPPROTO_TCP, SOCK_STREAM},
		{21, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(10, "ftp", 2, svc_10);
	static const struct service svc_11[] = {
		{22, IPPROTO_TCP, SOCK_STREAM},
		{22, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(11, "ssh", 2, svc_11);
	static const struct service svc_12[] = {
		{23, IPPROTO_TCP, SOCK_STREAM},
		{23, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(12, "telnet", 2, svc_12);
	static const struct service svc_13[] = {
		{25, IPPROTO_TCP, SOCK_STREAM},
		{25, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(13, "smtp", 2, svc_13);
	static const struct service svc_14[] = {
		{27, IPPROTO_TCP, SOCK_STREAM},
		{27, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(14, "nsw-fe", 2, svc_14);
	static const struct service svc_15[] = {
		{29, IPPROTO_TCP, SOCK_STREAM},
		{29, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(15, "msg-icp", 2, svc_15);
	static const struct service svc_16[] = {
		{31, IPPROTO_TCP, SOCK_STREAM},
		{31, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(16, "msg-auth", 2, svc_16);
	static const struct service svc_17[] = {
		{33, IPPROTO_TCP, SOCK_STREAM},
		{33, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(17, "dsp", 2, svc_17);
	static const struct service svc_18[] = {
		{37, IPPROTO_TCP, SOCK_STREAM},
		{37, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(18, "time", 2, svc_18);
	static const struct service svc_19[] = {
		{38, IPPROTO_TCP, SOCK_STREAM},
		{38, IPPROTO_UDP, SOCK_DGRAM},
		{256, IPPROTO_TCP, SOCK_STREAM},
		{256, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(19, "rap", 4, svc_19);
	static const struct service svc_20[] = {
		{39, IPPROTO_TCP, SOCK_STREAM},
		{39, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(20, "rlp", 2, svc_20);
	static const struct service svc_21[] = {
		{41, IPPROTO_TCP, SOCK_STREAM},
		{41, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(21, "graphics", 2, svc_21);
	static const struct service svc_22[] = {
		{42, IPPROTO_TCP, SOCK_STREAM},
		{42, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(22, "name", 2, svc_22);
	static const struct service svc_23[] = {
		{42, IPPROTO_TCP, SOCK_STREAM},
		{42, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(23, "nameserver", 2, svc_23);
	static const struct service svc_24[] = {
		{43, IPPROTO_TCP, SOCK_STREAM},
		{43, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(24, "nicname", 2, svc_24);
	static const struct service svc_25[] = {
		{44, IPPROTO_TCP, SOCK_STREAM},
		{44, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(25, "mpm-flags", 2, svc_25);
	static const struct service svc_26[] = {
		{45, IPPROTO_TCP, SOCK_STREAM},
		{45, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(26, "mpm", 2, svc_26);
	static const struct service svc_27[] = {
		{46, IPPROTO_TCP, SOCK_STREAM},
		{46, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(27, "mpm-snd", 2, svc_27);
	static const struct service svc_28[] = {
		{48, IPPROTO_TCP, SOCK_STREAM},
		{48, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(28, "auditd", 2, svc_28);
	static const struct service svc_29[] = {
		{49, IPPROTO_TCP, SOCK_STREAM},
		{49, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(29, "tacacs", 2, svc_29);
	static const struct service svc_30[] = {
		{50, IPPROTO_TCP, SOCK_STREAM},
		{50, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(30, "re-mail-ck", 2, svc_30);
	static const struct service svc_31[] = {
		{52, IPPROTO_TCP, SOCK_STREAM},
		{52, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(31, "xns-time", 2, svc_31);
	static const struct service svc_32[] = {
		{53, IPPROTO_TCP, SOCK_STREAM},
		{53, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(32, "domain", 2, svc_32);
	static const struct service svc_33[] = {
		{54, IPPROTO_TCP, SOCK_STREAM},
		{54, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(33, "xns-ch", 2, svc_33);
	static const struct service svc_34[] = {
		{55, IPPROTO_TCP, SOCK_STREAM},
		{55, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(34, "isi-gl", 2, svc_34);
	static const struct service svc_35[] = {
		{56, IPPROTO_TCP, SOCK_STREAM},
		{56, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(35, "xns-auth", 2, svc_35);
	static const struct service svc_36[] = {
		{58, IPPROTO_TCP, SOCK_STREAM},
		{58, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(36, "xns-mail", 2, svc_36);
	static const struct service svc_37[] = {
		{62, IPPROTO_TCP, SOCK_STREAM},
		{62, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(37, "acas", 2, svc_37);
	static const struct service svc_38[] = {
		{63, IPPROTO_TCP, SOCK_STREAM},
		{63, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(38, "whoispp", 2, svc_38);
	static const struct service svc_39[] = {
		{64, IPPROTO_TCP, SOCK_STREAM},
		{64, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(39, "covia", 2, svc_39);
	static const struct service svc_40[] = {
		{65, IPPROTO_TCP, SOCK_STREAM},
		{65, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(40, "tacacs-ds", 2, svc_40);
	static const struct service svc_41[] = {
		{66, IPPROTO_TCP, SOCK_STREAM},
		{66, IPPROTO_UDP, SOCK_DGRAM},
		{150, IPPROTO_TCP, SOCK_STREAM},
		{150, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(41, "sql-net", 4, svc_41);
	static const struct service svc_42[] = {
		{67, IPPROTO_TCP, SOCK_STREAM},
		{67, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(42, "bootps", 2, svc_42);
	static const struct service svc_43[] = {
		{68, IPPROTO_TCP, SOCK_STREAM},
		{68, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(43, "bootpc", 2, svc_43);
	static const struct service svc_44[] = {
		{69, IPPROTO_TCP, SOCK_STREAM},
		{69, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(44, "tftp", 2, svc_44);
	static const struct service svc_45[] = {
		{70, IPPROTO_TCP, SOCK_STREAM},
		{70, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(45, "gopher", 2, svc_45);
	static const struct service svc_46[] = {
		{71, IPPROTO_TCP, SOCK_STREAM},
		{71, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(46, "netrjs-1", 2, svc_46);
	static const struct service svc_47[] = {
		{72, IPPROTO_TCP, SOCK_STREAM},
		{72, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(47, "netrjs-2", 2, svc_47);
	static const struct service svc_48[] = {
		{73, IPPROTO_TCP, SOCK_STREAM},
		{73, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(48, "netrjs-3", 2, svc_48);
	static const struct service svc_49[] = {
		{74, IPPROTO_TCP, SOCK_STREAM},
		{74, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(49, "netrjs-4", 2, svc_49);
	static const struct service svc_50[] = {
		{76, IPPROTO_TCP, SOCK_STREAM},
		{76, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(50, "deos", 2, svc_50);
	static const struct service svc_51[] = {
		{78, IPPROTO_TCP, SOCK_STREAM},
		{78, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(51, "vettcp", 2, svc_51);
	static const struct service svc_52[] = {
		{79, IPPROTO_TCP, SOCK_STREAM},
		{79, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(52, "finger", 2, svc_52);
	static const struct service svc_53[] = {
		{80, IPPROTO_TCP, SOCK_STREAM},
		{80, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(53, "http", 2, svc_53);
	static const struct service svc_54[] = {
		{80, IPPROTO_TCP, SOCK_STREAM},
		{80, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(54, "www", 2, svc_54);
	static const struct service svc_55[] = {
		{80, IPPROTO_TCP, SOCK_STREAM},
		{80, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(55, "www-http", 2, svc_55);
	static const struct service svc_56[] = {
		{82, IPPROTO_TCP, SOCK_STREAM},
		{82, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(56, "xfer", 2, svc_56);
	static const struct service svc_57[] = {
		{83, IPPROTO_TCP, SOCK_STREAM},
		{83, IPPROTO_UDP, SOCK_DGRAM},
		{85, IPPROTO_TCP, SOCK_STREAM},
		{85, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(57, "mit-ml-dev", 4, svc_57);
	static const struct service svc_58[] = {
		{84, IPPROTO_TCP, SOCK_STREAM},
		{84, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(58, "ctf", 2, svc_58);
	static const struct service svc_59[] = {
		{86, IPPROTO_TCP, SOCK_STREAM},
		{86, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(59, "mfcobol", 2, svc_59);
	static const struct service svc_60[] = {
		{88, IPPROTO_TCP, SOCK_STREAM},
		{88, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(60, "kerberos", 2, svc_60);
	static const struct service svc_61[] = {
		{89, IPPROTO_TCP, SOCK_STREAM},
		{89, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(61, "su-mit-tg", 2, svc_61);
	static const struct service svc_62[] = {
		{90, IPPROTO_TCP, SOCK_STREAM},
		{90, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(62, "dnsix", 2, svc_62);
	static const struct service svc_63[] = {
		{91, IPPROTO_TCP, SOCK_STREAM},
		{91, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(63, "mit-dov", 2, svc_63);
	static const struct service svc_64[] = {
		{92, IPPROTO_TCP, SOCK_STREAM},
		{92, IPPROTO_UDP, SOCK_DGRAM},
		{4045, IPPROTO_TCP, SOCK_STREAM},
		{4045, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(64, "npp", 4, svc_64);
	static const struct service svc_65[] = {
		{93, IPPROTO_TCP, SOCK_STREAM},
		{93, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(65, "dcp", 2, svc_65);
	static const struct service svc_66[] = {
		{94, IPPROTO_TCP, SOCK_STREAM},
		{94, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(66, "objcall", 2, svc_66);
	static const struct service svc_67[] = {
		{95, IPPROTO_TCP, SOCK_STREAM},
		{95, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(67, "supdup", 2, svc_67);
	static const struct service svc_68[] = {
		{96, IPPROTO_TCP, SOCK_STREAM},
		{96, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(68, "dixie", 2, svc_68);
	static const struct service svc_69[] = {
		{97, IPPROTO_TCP, SOCK_STREAM},
		{97, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(69, "swift-rvf", 2, svc_69);
	static const struct service svc_70[] = {
		{98, IPPROTO_TCP, SOCK_STREAM},
		{98, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(70, "tacnews", 2, svc_70);
	static const struct service svc_71[] = {
		{99, IPPROTO_TCP, SOCK_STREAM},
		{99, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(71, "metagram", 2, svc_71);
	static const struct service svc_72[] = {
		{101, IPPROTO_TCP, SOCK_STREAM},
		{101, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(72, "hostname", 2, svc_72);
	static const struct service svc_73[] = {
		{102, IPPROTO_TCP, SOCK_STREAM},
		{102, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(73, "iso-tsap", 2, svc_73);
	static const struct service svc_74[] = {
		{103, IPPROTO_TCP, SOCK_STREAM},
		{103, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(74, "gppitnp", 2, svc_74);
	static const struct service svc_75[] = {
		{104, IPPROTO_TCP, SOCK_STREAM},
		{104, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(75, "acr-nema", 2, svc_75);
	static const struct service svc_76[] = {
		{105, IPPROTO_TCP, SOCK_STREAM},
		{105, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(76, "cso", 2, svc_76);
	static const struct service svc_77[] = {
		{105, IPPROTO_TCP, SOCK_STREAM},
		{105, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(77, "csnet-ns", 2, svc_77);
	static const struct service svc_78[] = {
		{106, IPPROTO_TCP, SOCK_STREAM},
		{106, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(78, "3com-tsmux", 2, svc_78);
	static const struct service svc_79[] = {
		{107, IPPROTO_TCP, SOCK_STREAM},
		{107, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(79, "rtelnet", 2, svc_79);
	static const struct service svc_80[] = {
		{108, IPPROTO_TCP, SOCK_STREAM},
		{108, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(80, "snagas", 2, svc_80);
	static const struct service svc_81[] = {
		{109, IPPROTO_TCP, SOCK_STREAM},
		{109, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(81, "pop2", 2, svc_81);
	static const struct service svc_82[] = {
		{110, IPPROTO_TCP, SOCK_STREAM},
		{110, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(82, "pop3", 2, svc_82);
	static const struct service svc_83[] = {
		{111, IPPROTO_TCP, SOCK_STREAM},
		{111, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(83, "sunrpc", 2, svc_83);
	static const struct service svc_84[] = {
		{112, IPPROTO_TCP, SOCK_STREAM},
		{112, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(84, "mcidas", 2, svc_84);
	static const struct service svc_85[] = {
		{113, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(85, "ident", 1, svc_85);
	static const struct service svc_86[] = {
		{113, IPPROTO_TCP, SOCK_STREAM},
		{113, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(86, "auth", 2, svc_86);
	static const struct service svc_87[] = {
		{115, IPPROTO_TCP, SOCK_STREAM},
		{115, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(87, "sftp", 2, svc_87);
	static const struct service svc_88[] = {
		{116, IPPROTO_TCP, SOCK_STREAM},
		{116, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(88, "ansanotify", 2, svc_88);
	static const struct service svc_89[] = {
		{117, IPPROTO_TCP, SOCK_STREAM},
		{117, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(89, "uucp-path", 2, svc_89);
	static const struct service svc_90[] = {
		{118, IPPROTO_TCP, SOCK_STREAM},
		{118, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(90, "sqlserv", 2, svc_90);
	static const struct service svc_91[] = {
		{119, IPPROTO_TCP, SOCK_STREAM},
		{119, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(91, "nntp", 2, svc_91);
	static const struct service svc_92[] = {
		{120, IPPROTO_TCP, SOCK_STREAM},
		{120, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(92, "cfdptkt", 2, svc_92);
	static const struct service svc_93[] = {
		{121, IPPROTO_TCP, SOCK_STREAM},
		{121, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(93, "erpc", 2, svc_93);
	static const struct service svc_94[] = {
		{122, IPPROTO_TCP, SOCK_STREAM},
		{122, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(94, "smakynet", 2, svc_94);
	static const struct service svc_95[] = {
		{123, IPPROTO_TCP, SOCK_STREAM},
		{123, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(95, "ntp", 2, svc_95);
	static const struct service svc_96[] = {
		{124, IPPROTO_TCP, SOCK_STREAM},
		{124, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(96, "ansatrader", 2, svc_96);
	static const struct service svc_97[] = {
		{125, IPPROTO_TCP, SOCK_STREAM},
		{125, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(97, "locus-map", 2, svc_97);
	static const struct service svc_98[] = {
		{126, IPPROTO_TCP, SOCK_STREAM},
		{126, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(98, "nxedit", 2, svc_98);
	static const struct service svc_99[] = {
		{127, IPPROTO_TCP, SOCK_STREAM},
		{127, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(99, "locus-con", 2, svc_99);
	static const struct service svc_100[] = {
		{128, IPPROTO_TCP, SOCK_STREAM},
		{128, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(100, "gss-xlicen", 2, svc_100);
	static const struct service svc_101[] = {
		{129, IPPROTO_TCP, SOCK_STREAM},
		{129, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(101, "pwdgen", 2, svc_101);
	static const struct service svc_102[] = {
		{130, IPPROTO_TCP, SOCK_STREAM},
		{130, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(102, "cisco-fna", 2, svc_102);
	static const struct service svc_103[] = {
		{131, IPPROTO_TCP, SOCK_STREAM},
		{131, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(103, "cisco-tna", 2, svc_103);
	static const struct service svc_104[] = {
		{132, IPPROTO_TCP, SOCK_STREAM},
		{132, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(104, "cisco-sys", 2, svc_104);
	static const struct service svc_105[] = {
		{133, IPPROTO_TCP, SOCK_STREAM},
		{133, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(105, "statsrv", 2, svc_105);
	static const struct service svc_106[] = {
		{134, IPPROTO_TCP, SOCK_STREAM},
		{134, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(106, "ingres-net", 2, svc_106);
	static const struct service svc_107[] = {
		{135, IPPROTO_TCP, SOCK_STREAM},
		{135, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(107, "epmap", 2, svc_107);
	static const struct service svc_108[] = {
		{136, IPPROTO_TCP, SOCK_STREAM},
		{136, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(108, "profile", 2, svc_108);
	static const struct service svc_109[] = {
		{137, IPPROTO_TCP, SOCK_STREAM},
		{137, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(109, "netbios-ns", 2, svc_109);
	static const struct service svc_110[] = {
		{138, IPPROTO_TCP, SOCK_STREAM},
		{138, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(110, "netbios-dgm", 2, svc_110);
	static const struct service svc_111[] = {
		{139, IPPROTO_TCP, SOCK_STREAM},
		{139, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(111, "netbios-ssn", 2, svc_111);
	static const struct service svc_112[] = {
		{140, IPPROTO_TCP, SOCK_STREAM},
		{140, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(112, "emfis-data", 2, svc_112);
	static const struct service svc_113[] = {
		{141, IPPROTO_TCP, SOCK_STREAM},
		{141, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(113, "emfis-cntl", 2, svc_113);
	static const struct service svc_114[] = {
		{142, IPPROTO_TCP, SOCK_STREAM},
		{142, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(114, "bl-idm", 2, svc_114);
	static const struct service svc_115[] = {
		{143, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(115, "imap", 1, svc_115);
	static const struct service svc_116[] = {
		{144, IPPROTO_TCP, SOCK_STREAM},
		{144, IPPROTO_UDP, SOCK_DGRAM},
		{1797, IPPROTO_TCP, SOCK_STREAM},
		{1797, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(116, "uma", 4, svc_116);
	static const struct service svc_117[] = {
		{145, IPPROTO_TCP, SOCK_STREAM},
		{145, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(117, "uaac", 2, svc_117);
	static const struct service svc_118[] = {
		{146, IPPROTO_TCP, SOCK_STREAM},
		{146, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(118, "iso-tp0", 2, svc_118);
	static const struct service svc_119[] = {
		{147, IPPROTO_TCP, SOCK_STREAM},
		{147, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(119, "iso-ip", 2, svc_119);
	static const struct service svc_120[] = {
		{148, IPPROTO_TCP, SOCK_STREAM},
		{148, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(120, "jargon", 2, svc_120);
	static const struct service svc_121[] = {
		{149, IPPROTO_TCP, SOCK_STREAM},
		{149, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(121, "aed-512", 2, svc_121);
	static const struct service svc_122[] = {
		{151, IPPROTO_TCP, SOCK_STREAM},
		{151, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(122, "hems", 2, svc_122);
	static const struct service svc_123[] = {
		{152, IPPROTO_TCP, SOCK_STREAM},
		{152, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(123, "bftp", 2, svc_123);
	static const struct service svc_124[] = {
		{153, IPPROTO_TCP, SOCK_STREAM},
		{153, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(124, "sgmp", 2, svc_124);
	static const struct service svc_125[] = {
		{154, IPPROTO_TCP, SOCK_STREAM},
		{154, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(125, "netsc-prod", 2, svc_125);
	static const struct service svc_126[] = {
		{155, IPPROTO_TCP, SOCK_STREAM},
		{155, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(126, "netsc-dev", 2, svc_126);
	static const struct service svc_127[] = {
		{156, IPPROTO_TCP, SOCK_STREAM},
		{156, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(127, "sqlsrv", 2, svc_127);
	static const struct service svc_128[] = {
		{157, IPPROTO_TCP, SOCK_STREAM},
		{157, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(128, "knet-cmp", 2, svc_128);
	static const struct service svc_129[] = {
		{158, IPPROTO_TCP, SOCK_STREAM},
		{158, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(129, "pcmail-srv", 2, svc_129);
	static const struct service svc_130[] = {
		{159, IPPROTO_TCP, SOCK_STREAM},
		{159, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(130, "nss-routing", 2, svc_130);
	static const struct service svc_131[] = {
		{160, IPPROTO_TCP, SOCK_STREAM},
		{160, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(131, "sgmp-traps", 2, svc_131);
	static const struct service svc_132[] = {
		{161, IPPROTO_TCP, SOCK_STREAM},
		{161, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(132, "snmp", 2, svc_132);
	static const struct service svc_133[] = {
		{162, IPPROTO_TCP, SOCK_STREAM},
		{162, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(133, "snmptrap", 2, svc_133);
	static const struct service svc_134[] = {
		{163, IPPROTO_TCP, SOCK_STREAM},
		{163, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(134, "cmip-man", 2, svc_134);
	static const struct service svc_135[] = {
		{164, IPPROTO_TCP, SOCK_STREAM},
		{164, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(135, "cmip-agent", 2, svc_135);
	static const struct service svc_136[] = {
		{165, IPPROTO_TCP, SOCK_STREAM},
		{165, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(136, "xns-courier", 2, svc_136);
	static const struct service svc_137[] = {
		{166, IPPROTO_TCP, SOCK_STREAM},
		{166, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(137, "s-net", 2, svc_137);
	static const struct service svc_138[] = {
		{167, IPPROTO_TCP, SOCK_STREAM},
		{167, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(138, "namp", 2, svc_138);
	static const struct service svc_139[] = {
		{168, IPPROTO_TCP, SOCK_STREAM},
		{168, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(139, "rsvd", 2, svc_139);
	static const struct service svc_140[] = {
		{169, IPPROTO_TCP, SOCK_STREAM},
		{169, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(140, "send", 2, svc_140);
	static const struct service svc_141[] = {
		{170, IPPROTO_TCP, SOCK_STREAM},
		{170, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(141, "print-srv", 2, svc_141);
	static const struct service svc_142[] = {
		{171, IPPROTO_TCP, SOCK_STREAM},
		{171, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(142, "multiplex", 2, svc_142);
	static const struct service svc_143[] = {
		{172, IPPROTO_TCP, SOCK_STREAM},
		{172, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(143, "cl-1", 2, svc_143);
	static const struct service svc_144[] = {
		{173, IPPROTO_TCP, SOCK_STREAM},
		{173, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(144, "xyplex-mux", 2, svc_144);
	static const struct service svc_145[] = {
		{174, IPPROTO_TCP, SOCK_STREAM},
		{174, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(145, "mailq", 2, svc_145);
	static const struct service svc_146[] = {
		{175, IPPROTO_TCP, SOCK_STREAM},
		{175, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(146, "vmnet", 2, svc_146);
	static const struct service svc_147[] = {
		{176, IPPROTO_TCP, SOCK_STREAM},
		{176, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(147, "genrad-mux", 2, svc_147);
	static const struct service svc_148[] = {
		{177, IPPROTO_TCP, SOCK_STREAM},
		{177, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(148, "xdmcp", 2, svc_148);
	static const struct service svc_149[] = {
		{178, IPPROTO_TCP, SOCK_STREAM},
		{178, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(149, "nextstep", 2, svc_149);
	static const struct service svc_150[] = {
		{179, IPPROTO_TCP, SOCK_STREAM},
		{179, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(150, "bgp", 2, svc_150);
	static const struct service svc_151[] = {
		{180, IPPROTO_TCP, SOCK_STREAM},
		{180, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(151, "ris", 2, svc_151);
	static const struct service svc_152[] = {
		{181, IPPROTO_TCP, SOCK_STREAM},
		{181, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(152, "unify", 2, svc_152);
	static const struct service svc_153[] = {
		{182, IPPROTO_TCP, SOCK_STREAM},
		{182, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(153, "audit", 2, svc_153);
	static const struct service svc_154[] = {
		{183, IPPROTO_TCP, SOCK_STREAM},
		{183, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(154, "ocbinder", 2, svc_154);
	static const struct service svc_155[] = {
		{184, IPPROTO_TCP, SOCK_STREAM},
		{184, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(155, "ocserver", 2, svc_155);
	static const struct service svc_156[] = {
		{185, IPPROTO_TCP, SOCK_STREAM},
		{185, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(156, "remote-kis", 2, svc_156);
	static const struct service svc_157[] = {
		{186, IPPROTO_TCP, SOCK_STREAM},
		{186, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(157, "kis", 2, svc_157);
	static const struct service svc_158[] = {
		{187, IPPROTO_TCP, SOCK_STREAM},
		{187, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(158, "aci", 2, svc_158);
	static const struct service svc_159[] = {
		{188, IPPROTO_TCP, SOCK_STREAM},
		{188, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(159, "mumps", 2, svc_159);
	static const struct service svc_160[] = {
		{189, IPPROTO_TCP, SOCK_STREAM},
		{189, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(160, "qft", 2, svc_160);
	static const struct service svc_161[] = {
		{190, IPPROTO_TCP, SOCK_STREAM},
		{190, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(161, "gacp", 2, svc_161);
	static const struct service svc_162[] = {
		{191, IPPROTO_TCP, SOCK_STREAM},
		{191, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(162, "prospero", 2, svc_162);
	static const struct service svc_163[] = {
		{192, IPPROTO_TCP, SOCK_STREAM},
		{192, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(163, "osu-nms", 2, svc_163);
	static const struct service svc_164[] = {
		{193, IPPROTO_TCP, SOCK_STREAM},
		{193, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(164, "srmp", 2, svc_164);
	static const struct service svc_165[] = {
		{194, IPPROTO_TCP, SOCK_STREAM},
		{194, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(165, "irc", 2, svc_165);
	static const struct service svc_166[] = {
		{195, IPPROTO_TCP, SOCK_STREAM},
		{195, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(166, "dn6-nlm-aud", 2, svc_166);
	static const struct service svc_167[] = {
		{196, IPPROTO_TCP, SOCK_STREAM},
		{196, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(167, "dn6-smm-red", 2, svc_167);
	static const struct service svc_168[] = {
		{197, IPPROTO_TCP, SOCK_STREAM},
		{197, IPPROTO_UDP, SOCK_DGRAM},
		{2047, IPPROTO_TCP, SOCK_STREAM},
		{2047, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(168, "dls", 4, svc_168);
	static const struct service svc_169[] = {
		{198, IPPROTO_TCP, SOCK_STREAM},
		{198, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(169, "dls-mon", 2, svc_169);
	static const struct service svc_170[] = {
		{199, IPPROTO_TCP, SOCK_STREAM},
		{199, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(170, "smux", 2, svc_170);
	static const struct service svc_171[] = {
		{200, IPPROTO_TCP, SOCK_STREAM},
		{200, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(171, "src", 2, svc_171);
	static const struct service svc_172[] = {
		{201, IPPROTO_TCP, SOCK_STREAM},
		{201, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(172, "at-rtmp", 2, svc_172);
	static const struct service svc_173[] = {
		{202, IPPROTO_TCP, SOCK_STREAM},
		{202, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(173, "at-nbp", 2, svc_173);
	static const struct service svc_174[] = {
		{203, IPPROTO_TCP, SOCK_STREAM},
		{203, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(174, "at-3", 2, svc_174);
	static const struct service svc_175[] = {
		{204, IPPROTO_TCP, SOCK_STREAM},
		{204, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(175, "at-echo", 2, svc_175);
	static const struct service svc_176[] = {
		{205, IPPROTO_TCP, SOCK_STREAM},
		{205, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(176, "at-5", 2, svc_176);
	static const struct service svc_177[] = {
		{206, IPPROTO_TCP, SOCK_STREAM},
		{206, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(177, "at-zis", 2, svc_177);
	static const struct service svc_178[] = {
		{207, IPPROTO_TCP, SOCK_STREAM},
		{207, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(178, "at-7", 2, svc_178);
	static const struct service svc_179[] = {
		{208, IPPROTO_TCP, SOCK_STREAM},
		{208, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(179, "at-8", 2, svc_179);
	static const struct service svc_180[] = {
		{209, IPPROTO_TCP, SOCK_STREAM},
		{209, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(180, "qmtp", 2, svc_180);
	static const struct service svc_181[] = {
		{210, IPPROTO_TCP, SOCK_STREAM},
		{210, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(181, "z39-50", 2, svc_181);
	static const struct service svc_182[] = {
		{211, IPPROTO_TCP, SOCK_STREAM},
		{211, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(182, "914c-g", 2, svc_182);
	static const struct service svc_183[] = {
		{212, IPPROTO_TCP, SOCK_STREAM},
		{212, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(183, "anet", 2, svc_183);
	static const struct service svc_184[] = {
		{213, IPPROTO_TCP, SOCK_STREAM},
		{213, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(184, "ipx", 2, svc_184);
	static const struct service svc_185[] = {
		{214, IPPROTO_TCP, SOCK_STREAM},
		{214, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(185, "vmpwscs", 2, svc_185);
	static const struct service svc_186[] = {
		{215, IPPROTO_TCP, SOCK_STREAM},
		{215, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(186, "softpc", 2, svc_186);
	static const struct service svc_187[] = {
		{216, IPPROTO_TCP, SOCK_STREAM},
		{216, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(187, "CAIlic", 2, svc_187);
	static const struct service svc_188[] = {
		{217, IPPROTO_TCP, SOCK_STREAM},
		{217, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(188, "dbase", 2, svc_188);
	static const struct service svc_189[] = {
		{218, IPPROTO_TCP, SOCK_STREAM},
		{218, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(189, "mpp", 2, svc_189);
	static const struct service svc_190[] = {
		{219, IPPROTO_TCP, SOCK_STREAM},
		{219, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(190, "uarps", 2, svc_190);
	static const struct service svc_191[] = {
		{220, IPPROTO_TCP, SOCK_STREAM},
		{220, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(191, "imap3", 2, svc_191);
	static const struct service svc_192[] = {
		{221, IPPROTO_TCP, SOCK_STREAM},
		{221, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(192, "fln-spx", 2, svc_192);
	static const struct service svc_193[] = {
		{222, IPPROTO_TCP, SOCK_STREAM},
		{222, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(193, "rsh-spx", 2, svc_193);
	static const struct service svc_194[] = {
		{223, IPPROTO_TCP, SOCK_STREAM},
		{223, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(194, "cdc", 2, svc_194);
	static const struct service svc_195[] = {
		{224, IPPROTO_TCP, SOCK_STREAM},
		{224, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(195, "masqdialer", 2, svc_195);
	static const struct service svc_196[] = {
		{242, IPPROTO_TCP, SOCK_STREAM},
		{242, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(196, "direct", 2, svc_196);
	static const struct service svc_197[] = {
		{243, IPPROTO_TCP, SOCK_STREAM},
		{243, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(197, "sur-meas", 2, svc_197);
	static const struct service svc_198[] = {
		{244, IPPROTO_TCP, SOCK_STREAM},
		{244, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(198, "inbusiness", 2, svc_198);
	static const struct service svc_199[] = {
		{245, IPPROTO_TCP, SOCK_STREAM},
		{245, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(199, "link", 2, svc_199);
	static const struct service svc_200[] = {
		{246, IPPROTO_TCP, SOCK_STREAM},
		{246, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(200, "dsp3270", 2, svc_200);
	static const struct service svc_201[] = {
		{247, IPPROTO_TCP, SOCK_STREAM},
		{247, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(201, "subntbcst-tftp", 2, svc_201);
	static const struct service svc_202[] = {
		{248, IPPROTO_TCP, SOCK_STREAM},
		{248, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(202, "bhfhs", 2, svc_202);
	static const struct service svc_203[] = {
		{257, IPPROTO_TCP, SOCK_STREAM},
		{257, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(203, "set", 2, svc_203);
	static const struct service svc_204[] = {
		{259, IPPROTO_TCP, SOCK_STREAM},
		{259, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(204, "esro-gen", 2, svc_204);
	static const struct service svc_205[] = {
		{260, IPPROTO_TCP, SOCK_STREAM},
		{260, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(205, "openport", 2, svc_205);
	static const struct service svc_206[] = {
		{261, IPPROTO_TCP, SOCK_STREAM},
		{261, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(206, "nsiiops", 2, svc_206);
	static const struct service svc_207[] = {
		{262, IPPROTO_TCP, SOCK_STREAM},
		{262, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(207, "arcisdms", 2, svc_207);
	static const struct service svc_208[] = {
		{263, IPPROTO_TCP, SOCK_STREAM},
		{263, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(208, "hdap", 2, svc_208);
	static const struct service svc_209[] = {
		{264, IPPROTO_TCP, SOCK_STREAM},
		{264, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(209, "bgmp", 2, svc_209);
	static const struct service svc_210[] = {
		{265, IPPROTO_TCP, SOCK_STREAM},
		{265, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(210, "x-bone-ctl", 2, svc_210);
	static const struct service svc_211[] = {
		{266, IPPROTO_TCP, SOCK_STREAM},
		{266, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(211, "sst", 2, svc_211);
	static const struct service svc_212[] = {
		{267, IPPROTO_TCP, SOCK_STREAM},
		{267, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(212, "td-service", 2, svc_212);
	static const struct service svc_213[] = {
		{268, IPPROTO_TCP, SOCK_STREAM},
		{268, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(213, "td-replica", 2, svc_213);
	static const struct service svc_214[] = {
		{269, IPPROTO_TCP, SOCK_STREAM},
		{269, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(214, "manet", 2, svc_214);
	static const struct service svc_215[] = {
		{270, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(215, "gist", 1, svc_215);
	static const struct service svc_216[] = {
		{271, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(216, "pt-tls", 1, svc_216);
	static const struct service svc_217[] = {
		{280, IPPROTO_TCP, SOCK_STREAM},
		{280, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(217, "http-mgmt", 2, svc_217);
	static const struct service svc_218[] = {
		{281, IPPROTO_TCP, SOCK_STREAM},
		{281, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(218, "personal-link", 2, svc_218);
	static const struct service svc_219[] = {
		{282, IPPROTO_TCP, SOCK_STREAM},
		{282, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(219, "cableport-ax", 2, svc_219);
	static const struct service svc_220[] = {
		{283, IPPROTO_TCP, SOCK_STREAM},
		{283, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(220, "rescap", 2, svc_220);
	static const struct service svc_221[] = {
		{284, IPPROTO_TCP, SOCK_STREAM},
		{284, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(221, "corerjd", 2, svc_221);
	static const struct service svc_222[] = {
		{286, IPPROTO_TCP, SOCK_STREAM},
		{286, IPPROTO_UDP, SOCK_DGRAM},
		{2849, IPPROTO_TCP, SOCK_STREAM},
		{2849, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(222, "fxp", 4, svc_222);
	static const struct service svc_223[] = {
		{287, IPPROTO_TCP, SOCK_STREAM},
		{287, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(223, "k-block", 2, svc_223);
	static const struct service svc_224[] = {
		{308, IPPROTO_TCP, SOCK_STREAM},
		{308, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(224, "novastorbakcup", 2, svc_224);
	static const struct service svc_225[] = {
		{309, IPPROTO_TCP, SOCK_STREAM},
		{309, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(225, "entrusttime", 2, svc_225);
	static const struct service svc_226[] = {
		{310, IPPROTO_TCP, SOCK_STREAM},
		{310, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(226, "bhmds", 2, svc_226);
	static const struct service svc_227[] = {
		{311, IPPROTO_TCP, SOCK_STREAM},
		{311, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(227, "asip-webadmin", 2, svc_227);
	static const struct service svc_228[] = {
		{312, IPPROTO_TCP, SOCK_STREAM},
		{312, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(228, "vslmp", 2, svc_228);
	static const struct service svc_229[] = {
		{313, IPPROTO_TCP, SOCK_STREAM},
		{313, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(229, "magenta-logic", 2, svc_229);
	static const struct service svc_230[] = {
		{314, IPPROTO_TCP, SOCK_STREAM},
		{314, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(230, "opalis-robot", 2, svc_230);
	static const struct service svc_231[] = {
		{315, IPPROTO_TCP, SOCK_STREAM},
		{315, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(231, "dpsi", 2, svc_231);
	static const struct service svc_232[] = {
		{316, IPPROTO_TCP, SOCK_STREAM},
		{316, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(232, "decauth", 2, svc_232);
	static const struct service svc_233[] = {
		{317, IPPROTO_TCP, SOCK_STREAM},
		{317, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(233, "zannet", 2, svc_233);
	static const struct service svc_234[] = {
		{318, IPPROTO_TCP, SOCK_STREAM},
		{318, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(234, "pkix-timestamp", 2, svc_234);
	static const struct service svc_235[] = {
		{319, IPPROTO_TCP, SOCK_STREAM},
		{319, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(235, "ptp-event", 2, svc_235);
	static const struct service svc_236[] = {
		{320, IPPROTO_TCP, SOCK_STREAM},
		{320, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(236, "ptp-general", 2, svc_236);
	static const struct service svc_237[] = {
		{321, IPPROTO_TCP, SOCK_STREAM},
		{321, IPPROTO_UDP, SOCK_DGRAM},
		{1321, IPPROTO_TCP, SOCK_STREAM},
		{1321, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(237, "pip", 4, svc_237);
	static const struct service svc_238[] = {
		{322, IPPROTO_TCP, SOCK_STREAM},
		{322, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(238, "rtsps", 2, svc_238);
	static const struct service svc_239[] = {
		{323, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(239, "rpki-rtr", 1, svc_239);
	static const struct service svc_240[] = {
		{324, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(240, "rpki-rtr-tls", 1, svc_240);
	static const struct service svc_241[] = {
		{333, IPPROTO_TCP, SOCK_STREAM},
		{333, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(241, "texar", 2, svc_241);
	static const struct service svc_242[] = {
		{344, IPPROTO_TCP, SOCK_STREAM},
		{344, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(242, "pdap", 2, svc_242);
	static const struct service svc_243[] = {
		{345, IPPROTO_TCP, SOCK_STREAM},
		{345, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(243, "pawserv", 2, svc_243);
	static const struct service svc_244[] = {
		{346, IPPROTO_TCP, SOCK_STREAM},
		{346, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(244, "zserv", 2, svc_244);
	static const struct service svc_245[] = {
		{347, IPPROTO_TCP, SOCK_STREAM},
		{347, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(245, "fatserv", 2, svc_245);
	static const struct service svc_246[] = {
		{348, IPPROTO_TCP, SOCK_STREAM},
		{348, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(246, "csi-sgwp", 2, svc_246);
	static const struct service svc_247[] = {
		{349, IPPROTO_TCP, SOCK_STREAM},
		{349, IPPROTO_UDP, SOCK_DGRAM},
		{5402, IPPROTO_TCP, SOCK_STREAM},
		{5402, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(247, "mftp", 4, svc_247);
	static const struct service svc_248[] = {
		{350, IPPROTO_TCP, SOCK_STREAM},
		{350, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(248, "matip-type-a", 2, svc_248);
	static const struct service svc_249[] = {
		{351, IPPROTO_TCP, SOCK_STREAM},
		{351, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(249, "matip-type-b", 2, svc_249);
	static const struct service svc_250[] = {
		{351, IPPROTO_TCP, SOCK_STREAM},
		{351, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(250, "bhoetty", 2, svc_250);
	static const struct service svc_251[] = {
		{352, IPPROTO_TCP, SOCK_STREAM},
		{352, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(251, "dtag-ste-sb", 2, svc_251);
	static const struct service svc_252[] = {
		{352, IPPROTO_TCP, SOCK_STREAM},
		{352, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(252, "bhoedap4", 2, svc_252);
	static const struct service svc_253[] = {
		{353, IPPROTO_TCP, SOCK_STREAM},
		{353, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(253, "ndsauth", 2, svc_253);
	static const struct service svc_254[] = {
		{354, IPPROTO_TCP, SOCK_STREAM},
		{354, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(254, "bh611", 2, svc_254);
	static const struct service svc_255[] = {
		{355, IPPROTO_TCP, SOCK_STREAM},
		{355, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(255, "datex-asn", 2, svc_255);
	static const struct service svc_256[] = {
		{356, IPPROTO_TCP, SOCK_STREAM},
		{356, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(256, "cloanto-net-1", 2, svc_256);
	static const struct service svc_257[] = {
		{357, IPPROTO_TCP, SOCK_STREAM},
		{357, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(257, "bhevent", 2, svc_257);
	static const struct service svc_258[] = {
		{358, IPPROTO_TCP, SOCK_STREAM},
		{358, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(258, "shrinkwrap", 2, svc_258);
	static const struct service svc_259[] = {
		{359, IPPROTO_TCP, SOCK_STREAM},
		{359, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(259, "nsrmp", 2, svc_259);
	static const struct service svc_260[] = {
		{360, IPPROTO_TCP, SOCK_STREAM},
		{360, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(260, "scoi2odialog", 2, svc_260);
	static const struct service svc_261[] = {
		{361, IPPROTO_TCP, SOCK_STREAM},
		{361, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(261, "semantix", 2, svc_261);
	static const struct service svc_262[] = {
		{362, IPPROTO_TCP, SOCK_STREAM},
		{362, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(262, "srssend", 2, svc_262);
	static const struct service svc_263[] = {
		{363, IPPROTO_TCP, SOCK_STREAM},
		{363, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(263, "rsvp-tunnel", 2, svc_263);
	static const struct service svc_264[] = {
		{364, IPPROTO_TCP, SOCK_STREAM},
		{364, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(264, "aurora-cmgr", 2, svc_264);
	static const struct service svc_265[] = {
		{365, IPPROTO_TCP, SOCK_STREAM},
		{365, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(265, "dtk", 2, svc_265);
	static const struct service svc_266[] = {
		{366, IPPROTO_TCP, SOCK_STREAM},
		{366, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(266, "odmr", 2, svc_266);
	static const struct service svc_267[] = {
		{367, IPPROTO_TCP, SOCK_STREAM},
		{367, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(267, "mortgageware", 2, svc_267);
	static const struct service svc_268[] = {
		{368, IPPROTO_TCP, SOCK_STREAM},
		{368, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(268, "qbikgdp", 2, svc_268);
	static const struct service svc_269[] = {
		{369, IPPROTO_TCP, SOCK_STREAM},
		{369, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(269, "rpc2portmap", 2, svc_269);
	static const struct service svc_270[] = {
		{370, IPPROTO_TCP, SOCK_STREAM},
		{370, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(270, "codaauth2", 2, svc_270);
	static const struct service svc_271[] = {
		{371, IPPROTO_TCP, SOCK_STREAM},
		{371, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(271, "clearcase", 2, svc_271);
	static const struct service svc_272[] = {
		{372, IPPROTO_TCP, SOCK_STREAM},
		{372, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(272, "ulistproc", 2, svc_272);
	static const struct service svc_273[] = {
		{373, IPPROTO_TCP, SOCK_STREAM},
		{373, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(273, "legent-1", 2, svc_273);
	static const struct service svc_274[] = {
		{374, IPPROTO_TCP, SOCK_STREAM},
		{374, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(274, "legent-2", 2, svc_274);
	static const struct service svc_275[] = {
		{375, IPPROTO_TCP, SOCK_STREAM},
		{375, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(275, "hassle", 2, svc_275);
	static const struct service svc_276[] = {
		{376, IPPROTO_TCP, SOCK_STREAM},
		{376, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(276, "nip", 2, svc_276);
	static const struct service svc_277[] = {
		{377, IPPROTO_TCP, SOCK_STREAM},
		{377, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(277, "tnETOS", 2, svc_277);
	static const struct service svc_278[] = {
		{378, IPPROTO_TCP, SOCK_STREAM},
		{378, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(278, "dsETOS", 2, svc_278);
	static const struct service svc_279[] = {
		{379, IPPROTO_TCP, SOCK_STREAM},
		{379, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(279, "is99c", 2, svc_279);
	static const struct service svc_280[] = {
		{380, IPPROTO_TCP, SOCK_STREAM},
		{380, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(280, "is99s", 2, svc_280);
	static const struct service svc_281[] = {
		{381, IPPROTO_TCP, SOCK_STREAM},
		{381, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(281, "hp-collector", 2, svc_281);
	static const struct service svc_282[] = {
		{382, IPPROTO_TCP, SOCK_STREAM},
		{382, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(282, "hp-managed-node", 2, svc_282);
	static const struct service svc_283[] = {
		{383, IPPROTO_TCP, SOCK_STREAM},
		{383, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(283, "hp-alarm-mgr", 2, svc_283);
	static const struct service svc_284[] = {
		{384, IPPROTO_TCP, SOCK_STREAM},
		{384, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(284, "arns", 2, svc_284);
	static const struct service svc_285[] = {
		{385, IPPROTO_TCP, SOCK_STREAM},
		{385, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(285, "ibm-app", 2, svc_285);
	static const struct service svc_286[] = {
		{386, IPPROTO_TCP, SOCK_STREAM},
		{386, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(286, "asa", 2, svc_286);
	static const struct service svc_287[] = {
		{387, IPPROTO_TCP, SOCK_STREAM},
		{387, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(287, "aurp", 2, svc_287);
	static const struct service svc_288[] = {
		{388, IPPROTO_TCP, SOCK_STREAM},
		{388, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(288, "unidata-ldm", 2, svc_288);
	static const struct service svc_289[] = {
		{389, IPPROTO_TCP, SOCK_STREAM},
		{389, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(289, "ldap", 2, svc_289);
	static const struct service svc_290[] = {
		{390, IPPROTO_TCP, SOCK_STREAM},
		{390, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(290, "uis", 2, svc_290);
	static const struct service svc_291[] = {
		{391, IPPROTO_TCP, SOCK_STREAM},
		{391, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(291, "synotics-relay", 2, svc_291);
	static const struct service svc_292[] = {
		{392, IPPROTO_TCP, SOCK_STREAM},
		{392, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(292, "synotics-broker", 2, svc_292);
	static const struct service svc_293[] = {
		{393, IPPROTO_TCP, SOCK_STREAM},
		{393, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(293, "meta5", 2, svc_293);
	static const struct service svc_294[] = {
		{394, IPPROTO_TCP, SOCK_STREAM},
		{394, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(294, "embl-ndt", 2, svc_294);
	static const struct service svc_295[] = {
		{395, IPPROTO_TCP, SOCK_STREAM},
		{395, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(295, "netcp", 2, svc_295);
	static const struct service svc_296[] = {
		{396, IPPROTO_TCP, SOCK_STREAM},
		{396, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(296, "netware-ip", 2, svc_296);
	static const struct service svc_297[] = {
		{397, IPPROTO_TCP, SOCK_STREAM},
		{397, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(297, "mptn", 2, svc_297);
	static const struct service svc_298[] = {
		{398, IPPROTO_TCP, SOCK_STREAM},
		{398, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(298, "kryptolan", 2, svc_298);
	static const struct service svc_299[] = {
		{399, IPPROTO_TCP, SOCK_STREAM},
		{399, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(299, "iso-tsap-c2", 2, svc_299);
	static const struct service svc_300[] = {
		{400, IPPROTO_TCP, SOCK_STREAM},
		{400, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(300, "osb-sd", 2, svc_300);
	static const struct service svc_301[] = {
		{401, IPPROTO_TCP, SOCK_STREAM},
		{401, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(301, "ups", 2, svc_301);
	static const struct service svc_302[] = {
		{402, IPPROTO_TCP, SOCK_STREAM},
		{402, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(302, "genie", 2, svc_302);
	static const struct service svc_303[] = {
		{403, IPPROTO_TCP, SOCK_STREAM},
		{403, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(303, "decap", 2, svc_303);
	static const struct service svc_304[] = {
		{404, IPPROTO_TCP, SOCK_STREAM},
		{404, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(304, "nced", 2, svc_304);
	static const struct service svc_305[] = {
		{405, IPPROTO_TCP, SOCK_STREAM},
		{405, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(305, "ncld", 2, svc_305);
	static const struct service svc_306[] = {
		{406, IPPROTO_TCP, SOCK_STREAM},
		{406, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(306, "imsp", 2, svc_306);
	static const struct service svc_307[] = {
		{407, IPPROTO_TCP, SOCK_STREAM},
		{407, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(307, "timbuktu", 2, svc_307);
	static const struct service svc_308[] = {
		{408, IPPROTO_TCP, SOCK_STREAM},
		{408, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(308, "prm-sm", 2, svc_308);
	static const struct service svc_309[] = {
		{409, IPPROTO_TCP, SOCK_STREAM},
		{409, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(309, "prm-nm", 2, svc_309);
	static const struct service svc_310[] = {
		{410, IPPROTO_TCP, SOCK_STREAM},
		{410, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(310, "decladebug", 2, svc_310);
	static const struct service svc_311[] = {
		{411, IPPROTO_TCP, SOCK_STREAM},
		{411, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(311, "rmt", 2, svc_311);
	static const struct service svc_312[] = {
		{412, IPPROTO_TCP, SOCK_STREAM},
		{412, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(312, "synoptics-trap", 2, svc_312);
	static const struct service svc_313[] = {
		{413, IPPROTO_TCP, SOCK_STREAM},
		{413, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(313, "smsp", 2, svc_313);
	static const struct service svc_314[] = {
		{414, IPPROTO_TCP, SOCK_STREAM},
		{414, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(314, "infoseek", 2, svc_314);
	static const struct service svc_315[] = {
		{415, IPPROTO_TCP, SOCK_STREAM},
		{415, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(315, "bnet", 2, svc_315);
	static const struct service svc_316[] = {
		{416, IPPROTO_TCP, SOCK_STREAM},
		{416, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(316, "silverplatter", 2, svc_316);
	static const struct service svc_317[] = {
		{417, IPPROTO_TCP, SOCK_STREAM},
		{417, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(317, "onmux", 2, svc_317);
	static const struct service svc_318[] = {
		{418, IPPROTO_TCP, SOCK_STREAM},
		{418, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(318, "hyper-g", 2, svc_318);
	static const struct service svc_319[] = {
		{419, IPPROTO_TCP, SOCK_STREAM},
		{419, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(319, "ariel1", 2, svc_319);
	static const struct service svc_320[] = {
		{420, IPPROTO_TCP, SOCK_STREAM},
		{420, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(320, "smpte", 2, svc_320);
	static const struct service svc_321[] = {
		{421, IPPROTO_TCP, SOCK_STREAM},
		{421, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(321, "ariel2", 2, svc_321);
	static const struct service svc_322[] = {
		{422, IPPROTO_TCP, SOCK_STREAM},
		{422, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(322, "ariel3", 2, svc_322);
	static const struct service svc_323[] = {
		{423, IPPROTO_TCP, SOCK_STREAM},
		{423, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(323, "opc-job-start", 2, svc_323);
	static const struct service svc_324[] = {
		{424, IPPROTO_TCP, SOCK_STREAM},
		{424, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(324, "opc-job-track", 2, svc_324);
	static const struct service svc_325[] = {
		{425, IPPROTO_TCP, SOCK_STREAM},
		{425, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(325, "icad-el", 2, svc_325);
	static const struct service svc_326[] = {
		{426, IPPROTO_TCP, SOCK_STREAM},
		{426, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(326, "smartsdp", 2, svc_326);
	static const struct service svc_327[] = {
		{427, IPPROTO_TCP, SOCK_STREAM},
		{427, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(327, "svrloc", 2, svc_327);
	static const struct service svc_328[] = {
		{428, IPPROTO_TCP, SOCK_STREAM},
		{428, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(328, "ocs-cmu", 2, svc_328);
	static const struct service svc_329[] = {
		{429, IPPROTO_TCP, SOCK_STREAM},
		{429, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(329, "ocs-amu", 2, svc_329);
	static const struct service svc_330[] = {
		{430, IPPROTO_TCP, SOCK_STREAM},
		{430, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(330, "utmpsd", 2, svc_330);
	static const struct service svc_331[] = {
		{431, IPPROTO_TCP, SOCK_STREAM},
		{431, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(331, "utmpcd", 2, svc_331);
	static const struct service svc_332[] = {
		{432, IPPROTO_TCP, SOCK_STREAM},
		{432, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(332, "iasd", 2, svc_332);
	static const struct service svc_333[] = {
		{433, IPPROTO_TCP, SOCK_STREAM},
		{433, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(333, "nnsp", 2, svc_333);
	static const struct service svc_334[] = {
		{434, IPPROTO_TCP, SOCK_STREAM},
		{434, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(334, "mobileip-agent", 2, svc_334);
	static const struct service svc_335[] = {
		{435, IPPROTO_TCP, SOCK_STREAM},
		{435, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(335, "mobilip-mn", 2, svc_335);
	static const struct service svc_336[] = {
		{436, IPPROTO_TCP, SOCK_STREAM},
		{436, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(336, "dna-cml", 2, svc_336);
	static const struct service svc_337[] = {
		{437, IPPROTO_TCP, SOCK_STREAM},
		{437, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(337, "comscm", 2, svc_337);
	static const struct service svc_338[] = {
		{438, IPPROTO_TCP, SOCK_STREAM},
		{438, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(338, "dsfgw", 2, svc_338);
	static const struct service svc_339[] = {
		{439, IPPROTO_TCP, SOCK_STREAM},
		{439, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(339, "dasp", 2, svc_339);
	static const struct service svc_340[] = {
		{440, IPPROTO_TCP, SOCK_STREAM},
		{440, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(340, "sgcp", 2, svc_340);
	static const struct service svc_341[] = {
		{441, IPPROTO_TCP, SOCK_STREAM},
		{441, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(341, "decvms-sysmgt", 2, svc_341);
	static const struct service svc_342[] = {
		{442, IPPROTO_TCP, SOCK_STREAM},
		{442, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(342, "cvc-hostd", 2, svc_342);
	static const struct service svc_343[] = {
		{443, IPPROTO_TCP, SOCK_STREAM},
		{443, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(343, "https", 2, svc_343);
	static const struct service svc_344[] = {
		{444, IPPROTO_TCP, SOCK_STREAM},
		{444, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(344, "snpp", 2, svc_344);
	static const struct service svc_345[] = {
		{445, IPPROTO_TCP, SOCK_STREAM},
		{445, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(345, "microsoft-ds", 2, svc_345);
	static const struct service svc_346[] = {
		{446, IPPROTO_TCP, SOCK_STREAM},
		{446, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(346, "ddm-rdb", 2, svc_346);
	static const struct service svc_347[] = {
		{447, IPPROTO_TCP, SOCK_STREAM},
		{447, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(347, "ddm-dfm", 2, svc_347);
	static const struct service svc_348[] = {
		{448, IPPROTO_TCP, SOCK_STREAM},
		{448, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(348, "ddm-ssl", 2, svc_348);
	static const struct service svc_349[] = {
		{449, IPPROTO_TCP, SOCK_STREAM},
		{449, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(349, "as-servermap", 2, svc_349);
	static const struct service svc_350[] = {
		{450, IPPROTO_TCP, SOCK_STREAM},
		{450, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(350, "tserver", 2, svc_350);
	static const struct service svc_351[] = {
		{451, IPPROTO_TCP, SOCK_STREAM},
		{451, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(351, "sfs-smp-net", 2, svc_351);
	static const struct service svc_352[] = {
		{452, IPPROTO_TCP, SOCK_STREAM},
		{452, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(352, "sfs-config", 2, svc_352);
	static const struct service svc_353[] = {
		{453, IPPROTO_TCP, SOCK_STREAM},
		{453, IPPROTO_UDP, SOCK_DGRAM},
		{3364, IPPROTO_TCP, SOCK_STREAM},
		{3364, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(353, "creativeserver", 4, svc_353);
	static const struct service svc_354[] = {
		{454, IPPROTO_TCP, SOCK_STREAM},
		{454, IPPROTO_UDP, SOCK_DGRAM},
		{3365, IPPROTO_TCP, SOCK_STREAM},
		{3365, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(354, "contentserver", 4, svc_354);
	static const struct service svc_355[] = {
		{455, IPPROTO_TCP, SOCK_STREAM},
		{455, IPPROTO_UDP, SOCK_DGRAM},
		{3366, IPPROTO_TCP, SOCK_STREAM},
		{3366, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(355, "creativepartnr", 4, svc_355);
	static const struct service svc_356[] = {
		{456, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(356, "macon-tcp", 1, svc_356);
	static const struct service svc_357[] = {
		{456, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(357, "macon-udp", 1, svc_357);
	static const struct service svc_358[] = {
		{457, IPPROTO_TCP, SOCK_STREAM},
		{457, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(358, "scohelp", 2, svc_358);
	static const struct service svc_359[] = {
		{458, IPPROTO_TCP, SOCK_STREAM},
		{458, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(359, "appleqtc", 2, svc_359);
	static const struct service svc_360[] = {
		{459, IPPROTO_TCP, SOCK_STREAM},
		{459, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(360, "ampr-rcmd", 2, svc_360);
	static const struct service svc_361[] = {
		{460, IPPROTO_TCP, SOCK_STREAM},
		{460, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(361, "skronk", 2, svc_361);
	static const struct service svc_362[] = {
		{461, IPPROTO_TCP, SOCK_STREAM},
		{461, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(362, "datasurfsrv", 2, svc_362);
	static const struct service svc_363[] = {
		{462, IPPROTO_TCP, SOCK_STREAM},
		{462, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(363, "datasurfsrvsec", 2, svc_363);
	static const struct service svc_364[] = {
		{463, IPPROTO_TCP, SOCK_STREAM},
		{463, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(364, "alpes", 2, svc_364);
	static const struct service svc_365[] = {
		{464, IPPROTO_TCP, SOCK_STREAM},
		{464, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(365, "kpasswd", 2, svc_365);
	static const struct service svc_366[] = {
		{465, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(366, "urd", 1, svc_366);
	static const struct service svc_367[] = {
		{465, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(367, "submissions", 1, svc_367);
	static const struct service svc_368[] = {
		{465, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(368, "igmpv3lite", 1, svc_368);
	static const struct service svc_369[] = {
		{466, IPPROTO_TCP, SOCK_STREAM},
		{466, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(369, "digital-vrc", 2, svc_369);
	static const struct service svc_370[] = {
		{467, IPPROTO_TCP, SOCK_STREAM},
		{467, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(370, "mylex-mapd", 2, svc_370);
	static const struct service svc_371[] = {
		{468, IPPROTO_TCP, SOCK_STREAM},
		{468, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(371, "photuris", 2, svc_371);
	static const struct service svc_372[] = {
		{469, IPPROTO_TCP, SOCK_STREAM},
		{469, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(372, "rcp", 2, svc_372);
	static const struct service svc_373[] = {
		{470, IPPROTO_TCP, SOCK_STREAM},
		{470, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(373, "scx-proxy", 2, svc_373);
	static const struct service svc_374[] = {
		{471, IPPROTO_TCP, SOCK_STREAM},
		{471, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(374, "mondex", 2, svc_374);
	static const struct service svc_375[] = {
		{472, IPPROTO_TCP, SOCK_STREAM},
		{472, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(375, "ljk-login", 2, svc_375);
	static const struct service svc_376[] = {
		{473, IPPROTO_TCP, SOCK_STREAM},
		{473, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(376, "hybrid-pop", 2, svc_376);
	static const struct service svc_377[] = {
		{474, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(377, "tn-tl-w1", 1, svc_377);
	static const struct service svc_378[] = {
		{474, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(378, "tn-tl-w2", 1, svc_378);
	static const struct service svc_379[] = {
		{475, IPPROTO_TCP, SOCK_STREAM},
		{475, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(379, "tcpnethaspsrv", 2, svc_379);
	static const struct service svc_380[] = {
		{476, IPPROTO_TCP, SOCK_STREAM},
		{476, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(380, "tn-tl-fd1", 2, svc_380);
	static const struct service svc_381[] = {
		{477, IPPROTO_TCP, SOCK_STREAM},
		{477, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(381, "ss7ns", 2, svc_381);
	static const struct service svc_382[] = {
		{478, IPPROTO_TCP, SOCK_STREAM},
		{478, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(382, "spsc", 2, svc_382);
	static const struct service svc_383[] = {
		{479, IPPROTO_TCP, SOCK_STREAM},
		{479, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(383, "iafserver", 2, svc_383);
	static const struct service svc_384[] = {
		{480, IPPROTO_TCP, SOCK_STREAM},
		{480, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(384, "iafdbase", 2, svc_384);
	static const struct service svc_385[] = {
		{481, IPPROTO_TCP, SOCK_STREAM},
		{481, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(385, "ph", 2, svc_385);
	static const struct service svc_386[] = {
		{482, IPPROTO_TCP, SOCK_STREAM},
		{482, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(386, "bgs-nsi", 2, svc_386);
	static const struct service svc_387[] = {
		{483, IPPROTO_TCP, SOCK_STREAM},
		{483, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(387, "ulpnet", 2, svc_387);
	static const struct service svc_388[] = {
		{484, IPPROTO_TCP, SOCK_STREAM},
		{484, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(388, "integra-sme", 2, svc_388);
	static const struct service svc_389[] = {
		{485, IPPROTO_TCP, SOCK_STREAM},
		{485, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(389, "powerburst", 2, svc_389);
	static const struct service svc_390[] = {
		{486, IPPROTO_TCP, SOCK_STREAM},
		{486, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(390, "avian", 2, svc_390);
	static const struct service svc_391[] = {
		{487, IPPROTO_TCP, SOCK_STREAM},
		{487, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(391, "saft", 2, svc_391);
	static const struct service svc_392[] = {
		{488, IPPROTO_TCP, SOCK_STREAM},
		{488, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(392, "gss-http", 2, svc_392);
	static const struct service svc_393[] = {
		{489, IPPROTO_TCP, SOCK_STREAM},
		{489, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(393, "nest-protocol", 2, svc_393);
	static const struct service svc_394[] = {
		{490, IPPROTO_TCP, SOCK_STREAM},
		{490, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(394, "micom-pfs", 2, svc_394);
	static const struct service svc_395[] = {
		{491, IPPROTO_TCP, SOCK_STREAM},
		{491, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(395, "go-login", 2, svc_395);
	static const struct service svc_396[] = {
		{492, IPPROTO_TCP, SOCK_STREAM},
		{492, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(396, "ticf-1", 2, svc_396);
	static const struct service svc_397[] = {
		{493, IPPROTO_TCP, SOCK_STREAM},
		{493, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(397, "ticf-2", 2, svc_397);
	static const struct service svc_398[] = {
		{494, IPPROTO_TCP, SOCK_STREAM},
		{494, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(398, "pov-ray", 2, svc_398);
	static const struct service svc_399[] = {
		{495, IPPROTO_TCP, SOCK_STREAM},
		{495, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(399, "intecourier", 2, svc_399);
	static const struct service svc_400[] = {
		{496, IPPROTO_TCP, SOCK_STREAM},
		{496, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(400, "pim-rp-disc", 2, svc_400);
	static const struct service svc_401[] = {
		{497, IPPROTO_TCP, SOCK_STREAM},
		{497, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(401, "retrospect", 2, svc_401);
	static const struct service svc_402[] = {
		{498, IPPROTO_TCP, SOCK_STREAM},
		{498, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(402, "siam", 2, svc_402);
	static const struct service svc_403[] = {
		{499, IPPROTO_TCP, SOCK_STREAM},
		{499, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(403, "iso-ill", 2, svc_403);
	static const struct service svc_404[] = {
		{500, IPPROTO_TCP, SOCK_STREAM},
		{500, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(404, "isakmp", 2, svc_404);
	static const struct service svc_405[] = {
		{501, IPPROTO_TCP, SOCK_STREAM},
		{501, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(405, "stmf", 2, svc_405);
	static const struct service svc_406[] = {
		{502, IPPROTO_TCP, SOCK_STREAM},
		{502, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(406, "mbap", 2, svc_406);
	static const struct service svc_407[] = {
		{503, IPPROTO_TCP, SOCK_STREAM},
		{503, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(407, "intrinsa", 2, svc_407);
	static const struct service svc_408[] = {
		{504, IPPROTO_TCP, SOCK_STREAM},
		{504, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(408, "citadel", 2, svc_408);
	static const struct service svc_409[] = {
		{505, IPPROTO_TCP, SOCK_STREAM},
		{505, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(409, "mailbox-lm", 2, svc_409);
	static const struct service svc_410[] = {
		{506, IPPROTO_TCP, SOCK_STREAM},
		{506, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(410, "ohimsrv", 2, svc_410);
	static const struct service svc_411[] = {
		{507, IPPROTO_TCP, SOCK_STREAM},
		{507, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(411, "crs", 2, svc_411);
	static const struct service svc_412[] = {
		{508, IPPROTO_TCP, SOCK_STREAM},
		{508, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(412, "xvttp", 2, svc_412);
	static const struct service svc_413[] = {
		{509, IPPROTO_TCP, SOCK_STREAM},
		{509, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(413, "snare", 2, svc_413);
	static const struct service svc_414[] = {
		{510, IPPROTO_TCP, SOCK_STREAM},
		{510, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(414, "fcp", 2, svc_414);
	static const struct service svc_415[] = {
		{511, IPPROTO_TCP, SOCK_STREAM},
		{511, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(415, "passgo", 2, svc_415);
	static const struct service svc_416[] = {
		{512, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(416, "exec", 1, svc_416);
	static const struct service svc_417[] = {
		{512, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(417, "comsat", 1, svc_417);
	static const struct service svc_418[] = {
		{512, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(418, "biff", 1, svc_418);
	static const struct service svc_419[] = {
		{513, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(419, "login", 1, svc_419);
	static const struct service svc_420[] = {
		{513, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(420, "who", 1, svc_420);
	static const struct service svc_421[] = {
		{514, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(421, "shell", 1, svc_421);
	static const struct service svc_422[] = {
		{514, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(422, "syslog", 1, svc_422);
	static const struct service svc_423[] = {
		{515, IPPROTO_TCP, SOCK_STREAM},
		{515, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(423, "printer", 2, svc_423);
	static const struct service svc_424[] = {
		{516, IPPROTO_TCP, SOCK_STREAM},
		{516, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(424, "videotex", 2, svc_424);
	static const struct service svc_425[] = {
		{517, IPPROTO_TCP, SOCK_STREAM},
		{517, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(425, "talk", 2, svc_425);
	static const struct service svc_426[] = {
		{518, IPPROTO_TCP, SOCK_STREAM},
		{518, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(426, "ntalk", 2, svc_426);
	static const struct service svc_427[] = {
		{519, IPPROTO_TCP, SOCK_STREAM},
		{519, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(427, "utime", 2, svc_427);
	static const struct service svc_428[] = {
		{520, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(428, "efs", 1, svc_428);
	static const struct service svc_429[] = {
		{520, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(429, "router", 1, svc_429);
	static const struct service svc_430[] = {
		{521, IPPROTO_TCP, SOCK_STREAM},
		{521, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(430, "ripng", 2, svc_430);
	static const struct service svc_431[] = {
		{522, IPPROTO_TCP, SOCK_STREAM},
		{522, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(431, "ulp", 2, svc_431);
	static const struct service svc_432[] = {
		{523, IPPROTO_TCP, SOCK_STREAM},
		{523, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(432, "ibm-db2", 2, svc_432);
	static const struct service svc_433[] = {
		{524, IPPROTO_TCP, SOCK_STREAM},
		{524, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(433, "ncp", 2, svc_433);
	static const struct service svc_434[] = {
		{525, IPPROTO_TCP, SOCK_STREAM},
		{525, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(434, "timed", 2, svc_434);
	static const struct service svc_435[] = {
		{526, IPPROTO_TCP, SOCK_STREAM},
		{526, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(435, "tempo", 2, svc_435);
	static const struct service svc_436[] = {
		{527, IPPROTO_TCP, SOCK_STREAM},
		{527, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(436, "stx", 2, svc_436);
	static const struct service svc_437[] = {
		{528, IPPROTO_TCP, SOCK_STREAM},
		{528, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(437, "custix", 2, svc_437);
	static const struct service svc_438[] = {
		{529, IPPROTO_TCP, SOCK_STREAM},
		{529, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(438, "irc-serv", 2, svc_438);
	static const struct service svc_439[] = {
		{530, IPPROTO_TCP, SOCK_STREAM},
		{530, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(439, "courier", 2, svc_439);
	static const struct service svc_440[] = {
		{531, IPPROTO_TCP, SOCK_STREAM},
		{531, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(440, "conference", 2, svc_440);
	static const struct service svc_441[] = {
		{532, IPPROTO_TCP, SOCK_STREAM},
		{532, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(441, "netnews", 2, svc_441);
	static const struct service svc_442[] = {
		{533, IPPROTO_TCP, SOCK_STREAM},
		{533, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(442, "netwall", 2, svc_442);
	static const struct service svc_443[] = {
		{534, IPPROTO_TCP, SOCK_STREAM},
		{534, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(443, "windream", 2, svc_443);
	static const struct service svc_444[] = {
		{535, IPPROTO_TCP, SOCK_STREAM},
		{535, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(444, "iiop", 2, svc_444);
	static const struct service svc_445[] = {
		{536, IPPROTO_TCP, SOCK_STREAM},
		{536, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(445, "opalis-rdv", 2, svc_445);
	static const struct service svc_446[] = {
		{537, IPPROTO_TCP, SOCK_STREAM},
		{537, IPPROTO_UDP, SOCK_DGRAM},
		{1790, IPPROTO_TCP, SOCK_STREAM},
		{1790, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(446, "nmsp", 4, svc_446);
	static const struct service svc_447[] = {
		{538, IPPROTO_TCP, SOCK_STREAM},
		{538, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(447, "gdomap", 2, svc_447);
	static const struct service svc_448[] = {
		{539, IPPROTO_TCP, SOCK_STREAM},
		{539, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(448, "apertus-ldp", 2, svc_448);
	static const struct service svc_449[] = {
		{540, IPPROTO_TCP, SOCK_STREAM},
		{540, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(449, "uucp", 2, svc_449);
	static const struct service svc_450[] = {
		{541, IPPROTO_TCP, SOCK_STREAM},
		{541, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(450, "uucp-rlogin", 2, svc_450);
	static const struct service svc_451[] = {
		{542, IPPROTO_TCP, SOCK_STREAM},
		{542, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(451, "commerce", 2, svc_451);
	static const struct service svc_452[] = {
		{543, IPPROTO_TCP, SOCK_STREAM},
		{543, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(452, "klogin", 2, svc_452);
	static const struct service svc_453[] = {
		{544, IPPROTO_TCP, SOCK_STREAM},
		{544, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(453, "kshell", 2, svc_453);
	static const struct service svc_454[] = {
		{545, IPPROTO_TCP, SOCK_STREAM},
		{545, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(454, "appleqtcsrvr", 2, svc_454);
	static const struct service svc_455[] = {
		{546, IPPROTO_TCP, SOCK_STREAM},
		{546, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(455, "dhcpv6-client", 2, svc_455);
	static const struct service svc_456[] = {
		{547, IPPROTO_TCP, SOCK_STREAM},
		{547, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(456, "dhcpv6-server", 2, svc_456);
	static const struct service svc_457[] = {
		{548, IPPROTO_TCP, SOCK_STREAM},
		{548, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(457, "afpovertcp", 2, svc_457);
	static const struct service svc_458[] = {
		{549, IPPROTO_TCP, SOCK_STREAM},
		{549, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(458, "idfp", 2, svc_458);
	static const struct service svc_459[] = {
		{550, IPPROTO_TCP, SOCK_STREAM},
		{550, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(459, "new-rwho", 2, svc_459);
	static const struct service svc_460[] = {
		{551, IPPROTO_TCP, SOCK_STREAM},
		{551, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(460, "cybercash", 2, svc_460);
	static const struct service svc_461[] = {
		{552, IPPROTO_TCP, SOCK_STREAM},
		{552, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(461, "devshr-nts", 2, svc_461);
	static const struct service svc_462[] = {
		{553, IPPROTO_TCP, SOCK_STREAM},
		{553, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(462, "pirp", 2, svc_462);
	static const struct service svc_463[] = {
		{554, IPPROTO_TCP, SOCK_STREAM},
		{554, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(463, "rtsp", 2, svc_463);
	static const struct service svc_464[] = {
		{555, IPPROTO_TCP, SOCK_STREAM},
		{555, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(464, "dsf", 2, svc_464);
	static const struct service svc_465[] = {
		{556, IPPROTO_TCP, SOCK_STREAM},
		{556, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(465, "remotefs", 2, svc_465);
	static const struct service svc_466[] = {
		{557, IPPROTO_TCP, SOCK_STREAM},
		{557, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(466, "openvms-sysipc", 2, svc_466);
	static const struct service svc_467[] = {
		{558, IPPROTO_TCP, SOCK_STREAM},
		{558, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(467, "sdnskmp", 2, svc_467);
	static const struct service svc_468[] = {
		{559, IPPROTO_TCP, SOCK_STREAM},
		{559, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(468, "teedtap", 2, svc_468);
	static const struct service svc_469[] = {
		{560, IPPROTO_TCP, SOCK_STREAM},
		{560, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(469, "rmonitor", 2, svc_469);
	static const struct service svc_470[] = {
		{561, IPPROTO_TCP, SOCK_STREAM},
		{561, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(470, "monitor", 2, svc_470);
	static const struct service svc_471[] = {
		{562, IPPROTO_TCP, SOCK_STREAM},
		{562, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(471, "chshell", 2, svc_471);
	static const struct service svc_472[] = {
		{563, IPPROTO_TCP, SOCK_STREAM},
		{563, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(472, "nntps", 2, svc_472);
	static const struct service svc_473[] = {
		{564, IPPROTO_TCP, SOCK_STREAM},
		{564, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(473, "9pfs", 2, svc_473);
	static const struct service svc_474[] = {
		{565, IPPROTO_TCP, SOCK_STREAM},
		{565, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(474, "whoami", 2, svc_474);
	static const struct service svc_475[] = {
		{566, IPPROTO_TCP, SOCK_STREAM},
		{566, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(475, "streettalk", 2, svc_475);
	static const struct service svc_476[] = {
		{567, IPPROTO_TCP, SOCK_STREAM},
		{567, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(476, "banyan-rpc", 2, svc_476);
	static const struct service svc_477[] = {
		{568, IPPROTO_TCP, SOCK_STREAM},
		{568, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(477, "ms-shuttle", 2, svc_477);
	static const struct service svc_478[] = {
		{569, IPPROTO_TCP, SOCK_STREAM},
		{569, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(478, "ms-rome", 2, svc_478);
	static const struct service svc_479[] = {
		{570, IPPROTO_TCP, SOCK_STREAM},
		{570, IPPROTO_UDP, SOCK_DGRAM},
		{571, IPPROTO_TCP, SOCK_STREAM},
		{571, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(479, "meter", 4, svc_479);
	static const struct service svc_480[] = {
		{572, IPPROTO_TCP, SOCK_STREAM},
		{572, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(480, "sonar", 2, svc_480);
	static const struct service svc_481[] = {
		{573, IPPROTO_TCP, SOCK_STREAM},
		{573, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(481, "banyan-vip", 2, svc_481);
	static const struct service svc_482[] = {
		{574, IPPROTO_TCP, SOCK_STREAM},
		{574, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(482, "ftp-agent", 2, svc_482);
	static const struct service svc_483[] = {
		{575, IPPROTO_TCP, SOCK_STREAM},
		{575, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(483, "vemmi", 2, svc_483);
	static const struct service svc_484[] = {
		{576, IPPROTO_TCP, SOCK_STREAM},
		{576, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(484, "ipcd", 2, svc_484);
	static const struct service svc_485[] = {
		{577, IPPROTO_TCP, SOCK_STREAM},
		{577, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(485, "vnas", 2, svc_485);
	static const struct service svc_486[] = {
		{578, IPPROTO_TCP, SOCK_STREAM},
		{578, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(486, "ipdd", 2, svc_486);
	static const struct service svc_487[] = {
		{579, IPPROTO_TCP, SOCK_STREAM},
		{579, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(487, "decbsrv", 2, svc_487);
	static const struct service svc_488[] = {
		{580, IPPROTO_TCP, SOCK_STREAM},
		{580, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(488, "sntp-heartbeat", 2, svc_488);
	static const struct service svc_489[] = {
		{581, IPPROTO_TCP, SOCK_STREAM},
		{581, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(489, "bdp", 2, svc_489);
	static const struct service svc_490[] = {
		{582, IPPROTO_TCP, SOCK_STREAM},
		{582, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(490, "scc-security", 2, svc_490);
	static const struct service svc_491[] = {
		{583, IPPROTO_TCP, SOCK_STREAM},
		{583, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(491, "philips-vc", 2, svc_491);
	static const struct service svc_492[] = {
		{584, IPPROTO_TCP, SOCK_STREAM},
		{584, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(492, "keyserver", 2, svc_492);
	static const struct service svc_493[] = {
		{586, IPPROTO_TCP, SOCK_STREAM},
		{586, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(493, "password-chg", 2, svc_493);
	static const struct service svc_494[] = {
		{587, IPPROTO_TCP, SOCK_STREAM},
		{587, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(494, "submission", 2, svc_494);
	static const struct service svc_495[] = {
		{588, IPPROTO_TCP, SOCK_STREAM},
		{588, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(495, "cal", 2, svc_495);
	static const struct service svc_496[] = {
		{589, IPPROTO_TCP, SOCK_STREAM},
		{589, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(496, "eyelink", 2, svc_496);
	static const struct service svc_497[] = {
		{590, IPPROTO_TCP, SOCK_STREAM},
		{590, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(497, "tns-cml", 2, svc_497);
	static const struct service svc_498[] = {
		{591, IPPROTO_TCP, SOCK_STREAM},
		{591, IPPROTO_UDP, SOCK_DGRAM},
		{8008, IPPROTO_TCP, SOCK_STREAM},
		{8008, IPPROTO_UDP, SOCK_DGRAM},
		{8080, IPPROTO_TCP, SOCK_STREAM},
		{8080, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(498, "http-alt", 6, svc_498);
	static const struct service svc_499[] = {
		{592, IPPROTO_TCP, SOCK_STREAM},
		{592, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(499, "eudora-set", 2, svc_499);
	static const struct service svc_500[] = {
		{593, IPPROTO_TCP, SOCK_STREAM},
		{593, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(500, "http-rpc-epmap", 2, svc_500);
	static const struct service svc_501[] = {
		{594, IPPROTO_TCP, SOCK_STREAM},
		{594, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(501, "tpip", 2, svc_501);
	static const struct service svc_502[] = {
		{595, IPPROTO_TCP, SOCK_STREAM},
		{595, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(502, "cab-protocol", 2, svc_502);
	static const struct service svc_503[] = {
		{596, IPPROTO_TCP, SOCK_STREAM},
		{596, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(503, "smsd", 2, svc_503);
	static const struct service svc_504[] = {
		{597, IPPROTO_TCP, SOCK_STREAM},
		{597, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(504, "ptcnameservice", 2, svc_504);
	static const struct service svc_505[] = {
		{598, IPPROTO_TCP, SOCK_STREAM},
		{598, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(505, "sco-websrvrmg3", 2, svc_505);
	static const struct service svc_506[] = {
		{599, IPPROTO_TCP, SOCK_STREAM},
		{599, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(506, "acp", 2, svc_506);
	static const struct service svc_507[] = {
		{600, IPPROTO_TCP, SOCK_STREAM},
		{600, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(507, "ipcserver", 2, svc_507);
	static const struct service svc_508[] = {
		{601, IPPROTO_TCP, SOCK_STREAM},
		{601, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(508, "syslog-conn", 2, svc_508);
	static const struct service svc_509[] = {
		{602, IPPROTO_TCP, SOCK_STREAM},
		{602, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(509, "xmlrpc-beep", 2, svc_509);
	static const struct service svc_510[] = {
		{603, IPPROTO_TCP, SOCK_STREAM},
		{603, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(510, "idxp", 2, svc_510);
	static const struct service svc_511[] = {
		{604, IPPROTO_TCP, SOCK_STREAM},
		{604, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(511, "tunnel", 2, svc_511);
	static const struct service svc_512[] = {
		{605, IPPROTO_TCP, SOCK_STREAM},
		{605, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(512, "soap-beep", 2, svc_512);
	static const struct service svc_513[] = {
		{606, IPPROTO_TCP, SOCK_STREAM},
		{606, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(513, "urm", 2, svc_513);
	static const struct service svc_514[] = {
		{607, IPPROTO_TCP, SOCK_STREAM},
		{607, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(514, "nqs", 2, svc_514);
	static const struct service svc_515[] = {
		{608, IPPROTO_TCP, SOCK_STREAM},
		{608, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(515, "sift-uft", 2, svc_515);
	static const struct service svc_516[] = {
		{609, IPPROTO_TCP, SOCK_STREAM},
		{609, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(516, "npmp-trap", 2, svc_516);
	static const struct service svc_517[] = {
		{610, IPPROTO_TCP, SOCK_STREAM},
		{610, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(517, "npmp-local", 2, svc_517);
	static const struct service svc_518[] = {
		{611, IPPROTO_TCP, SOCK_STREAM},
		{611, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(518, "npmp-gui", 2, svc_518);
	static const struct service svc_519[] = {
		{612, IPPROTO_TCP, SOCK_STREAM},
		{612, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(519, "hmmp-ind", 2, svc_519);
	static const struct service svc_520[] = {
		{613, IPPROTO_TCP, SOCK_STREAM},
		{613, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(520, "hmmp-op", 2, svc_520);
	static const struct service svc_521[] = {
		{614, IPPROTO_TCP, SOCK_STREAM},
		{614, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(521, "sshell", 2, svc_521);
	static const struct service svc_522[] = {
		{615, IPPROTO_TCP, SOCK_STREAM},
		{615, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(522, "sco-inetmgr", 2, svc_522);
	static const struct service svc_523[] = {
		{616, IPPROTO_TCP, SOCK_STREAM},
		{616, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(523, "sco-sysmgr", 2, svc_523);
	static const struct service svc_524[] = {
		{617, IPPROTO_TCP, SOCK_STREAM},
		{617, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(524, "sco-dtmgr", 2, svc_524);
	static const struct service svc_525[] = {
		{618, IPPROTO_TCP, SOCK_STREAM},
		{618, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(525, "dei-icda", 2, svc_525);
	static const struct service svc_526[] = {
		{619, IPPROTO_TCP, SOCK_STREAM},
		{619, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(526, "compaq-evm", 2, svc_526);
	static const struct service svc_527[] = {
		{620, IPPROTO_TCP, SOCK_STREAM},
		{620, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(527, "sco-websrvrmgr", 2, svc_527);
	static const struct service svc_528[] = {
		{621, IPPROTO_TCP, SOCK_STREAM},
		{621, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(528, "escp-ip", 2, svc_528);
	static const struct service svc_529[] = {
		{622, IPPROTO_TCP, SOCK_STREAM},
		{622, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(529, "collaborator", 2, svc_529);
	static const struct service svc_530[] = {
		{623, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(530, "oob-ws-http", 1, svc_530);
	static const struct service svc_531[] = {
		{623, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(531, "asf-rmcp", 1, svc_531);
	static const struct service svc_532[] = {
		{624, IPPROTO_TCP, SOCK_STREAM},
		{624, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(532, "cryptoadmin", 2, svc_532);
	static const struct service svc_533[] = {
		{625, IPPROTO_TCP, SOCK_STREAM},
		{625, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(533, "dec-dlm", 2, svc_533);
	static const struct service svc_534[] = {
		{626, IPPROTO_TCP, SOCK_STREAM},
		{626, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(534, "asia", 2, svc_534);
	static const struct service svc_535[] = {
		{627, IPPROTO_TCP, SOCK_STREAM},
		{627, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(535, "passgo-tivoli", 2, svc_535);
	static const struct service svc_536[] = {
		{628, IPPROTO_TCP, SOCK_STREAM},
		{628, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(536, "qmqp", 2, svc_536);
	static const struct service svc_537[] = {
		{629, IPPROTO_TCP, SOCK_STREAM},
		{629, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(537, "3com-amp3", 2, svc_537);
	static const struct service svc_538[] = {
		{630, IPPROTO_TCP, SOCK_STREAM},
		{630, IPPROTO_UDP, SOCK_DGRAM},
		{2371, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(538, "rda", 3, svc_538);
	static const struct service svc_539[] = {
		{631, IPPROTO_TCP, SOCK_STREAM},
		{631, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(539, "ipp", 2, svc_539);
	static const struct service svc_540[] = {
		{631, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(540, "ipps", 1, svc_540);
	static const struct service svc_541[] = {
		{632, IPPROTO_TCP, SOCK_STREAM},
		{632, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(541, "bmpp", 2, svc_541);
	static const struct service svc_542[] = {
		{633, IPPROTO_TCP, SOCK_STREAM},
		{633, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(542, "servstat", 2, svc_542);
	static const struct service svc_543[] = {
		{634, IPPROTO_TCP, SOCK_STREAM},
		{634, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(543, "ginad", 2, svc_543);
	static const struct service svc_544[] = {
		{635, IPPROTO_TCP, SOCK_STREAM},
		{635, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(544, "rlzdbase", 2, svc_544);
	static const struct service svc_545[] = {
		{636, IPPROTO_TCP, SOCK_STREAM},
		{636, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(545, "ldaps", 2, svc_545);
	static const struct service svc_546[] = {
		{637, IPPROTO_TCP, SOCK_STREAM},
		{637, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(546, "lanserver", 2, svc_546);
	static const struct service svc_547[] = {
		{638, IPPROTO_TCP, SOCK_STREAM},
		{638, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(547, "mcns-sec", 2, svc_547);
	static const struct service svc_548[] = {
		{639, IPPROTO_TCP, SOCK_STREAM},
		{639, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(548, "msdp", 2, svc_548);
	static const struct service svc_549[] = {
		{640, IPPROTO_TCP, SOCK_STREAM},
		{640, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(549, "entrust-sps", 2, svc_549);
	static const struct service svc_550[] = {
		{641, IPPROTO_TCP, SOCK_STREAM},
		{641, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(550, "repcmd", 2, svc_550);
	static const struct service svc_551[] = {
		{642, IPPROTO_TCP, SOCK_STREAM},
		{642, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(551, "esro-emsdp", 2, svc_551);
	static const struct service svc_552[] = {
		{643, IPPROTO_TCP, SOCK_STREAM},
		{643, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(552, "sanity", 2, svc_552);
	static const struct service svc_553[] = {
		{644, IPPROTO_TCP, SOCK_STREAM},
		{644, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(553, "dwr", 2, svc_553);
	static const struct service svc_554[] = {
		{645, IPPROTO_TCP, SOCK_STREAM},
		{645, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(554, "pssc", 2, svc_554);
	static const struct service svc_555[] = {
		{646, IPPROTO_TCP, SOCK_STREAM},
		{646, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(555, "ldp", 2, svc_555);
	static const struct service svc_556[] = {
		{647, IPPROTO_TCP, SOCK_STREAM},
		{647, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(556, "dhcp-failover", 2, svc_556);
	static const struct service svc_557[] = {
		{648, IPPROTO_TCP, SOCK_STREAM},
		{648, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(557, "rrp", 2, svc_557);
	static const struct service svc_558[] = {
		{649, IPPROTO_TCP, SOCK_STREAM},
		{649, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(558, "cadview-3d", 2, svc_558);
	static const struct service svc_559[] = {
		{650, IPPROTO_TCP, SOCK_STREAM},
		{650, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(559, "obex", 2, svc_559);
	static const struct service svc_560[] = {
		{651, IPPROTO_TCP, SOCK_STREAM},
		{651, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(560, "ieee-mms", 2, svc_560);
	static const struct service svc_561[] = {
		{652, IPPROTO_TCP, SOCK_STREAM},
		{652, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(561, "hello-port", 2, svc_561);
	static const struct service svc_562[] = {
		{653, IPPROTO_TCP, SOCK_STREAM},
		{653, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(562, "repscmd", 2, svc_562);
	static const struct service svc_563[] = {
		{654, IPPROTO_TCP, SOCK_STREAM},
		{654, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(563, "aodv", 2, svc_563);
	static const struct service svc_564[] = {
		{655, IPPROTO_TCP, SOCK_STREAM},
		{655, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(564, "tinc", 2, svc_564);
	static const struct service svc_565[] = {
		{656, IPPROTO_TCP, SOCK_STREAM},
		{656, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(565, "spmp", 2, svc_565);
	static const struct service svc_566[] = {
		{657, IPPROTO_TCP, SOCK_STREAM},
		{657, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(566, "rmc", 2, svc_566);
	static const struct service svc_567[] = {
		{658, IPPROTO_TCP, SOCK_STREAM},
		{658, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(567, "tenfold", 2, svc_567);
	static const struct service svc_568[] = {
		{660, IPPROTO_TCP, SOCK_STREAM},
		{660, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(568, "mac-srvr-admin", 2, svc_568);
	static const struct service svc_569[] = {
		{661, IPPROTO_TCP, SOCK_STREAM},
		{661, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(569, "hap", 2, svc_569);
	static const struct service svc_570[] = {
		{662, IPPROTO_TCP, SOCK_STREAM},
		{662, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(570, "pftp", 2, svc_570);
	static const struct service svc_571[] = {
		{663, IPPROTO_TCP, SOCK_STREAM},
		{663, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(571, "purenoise", 2, svc_571);
	static const struct service svc_572[] = {
		{664, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(572, "oob-ws-https", 1, svc_572);
	static const struct service svc_573[] = {
		{664, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(573, "asf-secure-rmcp", 1, svc_573);
	static const struct service svc_574[] = {
		{665, IPPROTO_TCP, SOCK_STREAM},
		{665, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(574, "sun-dr", 2, svc_574);
	static const struct service svc_575[] = {
		{666, IPPROTO_TCP, SOCK_STREAM},
		{666, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(575, "mdqs", 2, svc_575);
	static const struct service svc_576[] = {
		{666, IPPROTO_TCP, SOCK_STREAM},
		{666, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(576, "doom", 2, svc_576);
	static const struct service svc_577[] = {
		{667, IPPROTO_TCP, SOCK_STREAM},
		{667, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(577, "disclose", 2, svc_577);
	static const struct service svc_578[] = {
		{668, IPPROTO_TCP, SOCK_STREAM},
		{668, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(578, "mecomm", 2, svc_578);
	static const struct service svc_579[] = {
		{669, IPPROTO_TCP, SOCK_STREAM},
		{669, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(579, "meregister", 2, svc_579);
	static const struct service svc_580[] = {
		{670, IPPROTO_TCP, SOCK_STREAM},
		{670, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(580, "vacdsm-sws", 2, svc_580);
	static const struct service svc_581[] = {
		{671, IPPROTO_TCP, SOCK_STREAM},
		{671, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(581, "vacdsm-app", 2, svc_581);
	static const struct service svc_582[] = {
		{672, IPPROTO_TCP, SOCK_STREAM},
		{672, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(582, "vpps-qua", 2, svc_582);
	static const struct service svc_583[] = {
		{673, IPPROTO_TCP, SOCK_STREAM},
		{673, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(583, "cimplex", 2, svc_583);
	static const struct service svc_584[] = {
		{674, IPPROTO_TCP, SOCK_STREAM},
		{674, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(584, "acap", 2, svc_584);
	static const struct service svc_585[] = {
		{675, IPPROTO_TCP, SOCK_STREAM},
		{675, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(585, "dctp", 2, svc_585);
	static const struct service svc_586[] = {
		{676, IPPROTO_TCP, SOCK_STREAM},
		{676, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(586, "vpps-via", 2, svc_586);
	static const struct service svc_587[] = {
		{677, IPPROTO_TCP, SOCK_STREAM},
		{677, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(587, "vpp", 2, svc_587);
	static const struct service svc_588[] = {
		{678, IPPROTO_TCP, SOCK_STREAM},
		{678, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(588, "ggf-ncp", 2, svc_588);
	static const struct service svc_589[] = {
		{679, IPPROTO_TCP, SOCK_STREAM},
		{679, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(589, "mrm", 2, svc_589);
	static const struct service svc_590[] = {
		{680, IPPROTO_TCP, SOCK_STREAM},
		{680, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(590, "entrust-aaas", 2, svc_590);
	static const struct service svc_591[] = {
		{681, IPPROTO_TCP, SOCK_STREAM},
		{681, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(591, "entrust-aams", 2, svc_591);
	static const struct service svc_592[] = {
		{682, IPPROTO_TCP, SOCK_STREAM},
		{682, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(592, "xfr", 2, svc_592);
	static const struct service svc_593[] = {
		{683, IPPROTO_TCP, SOCK_STREAM},
		{683, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(593, "corba-iiop", 2, svc_593);
	static const struct service svc_594[] = {
		{684, IPPROTO_TCP, SOCK_STREAM},
		{684, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(594, "corba-iiop-ssl", 2, svc_594);
	static const struct service svc_595[] = {
		{685, IPPROTO_TCP, SOCK_STREAM},
		{685, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(595, "mdc-portmapper", 2, svc_595);
	static const struct service svc_596[] = {
		{686, IPPROTO_TCP, SOCK_STREAM},
		{686, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(596, "hcp-wismar", 2, svc_596);
	static const struct service svc_597[] = {
		{687, IPPROTO_TCP, SOCK_STREAM},
		{687, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(597, "asipregistry", 2, svc_597);
	static const struct service svc_598[] = {
		{688, IPPROTO_TCP, SOCK_STREAM},
		{688, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(598, "realm-rusd", 2, svc_598);
	static const struct service svc_599[] = {
		{689, IPPROTO_TCP, SOCK_STREAM},
		{689, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(599, "nmap", 2, svc_599);
	static const struct service svc_600[] = {
		{690, IPPROTO_TCP, SOCK_STREAM},
		{690, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(600, "vatp", 2, svc_600);
	static const struct service svc_601[] = {
		{691, IPPROTO_TCP, SOCK_STREAM},
		{691, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(601, "msexch-routing", 2, svc_601);
	static const struct service svc_602[] = {
		{692, IPPROTO_TCP, SOCK_STREAM},
		{692, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(602, "hyperwave-isp", 2, svc_602);
	static const struct service svc_603[] = {
		{693, IPPROTO_TCP, SOCK_STREAM},
		{693, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(603, "connendp", 2, svc_603);
	static const struct service svc_604[] = {
		{694, IPPROTO_TCP, SOCK_STREAM},
		{694, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(604, "ha-cluster", 2, svc_604);
	static const struct service svc_605[] = {
		{695, IPPROTO_TCP, SOCK_STREAM},
		{695, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(605, "ieee-mms-ssl", 2, svc_605);
	static const struct service svc_606[] = {
		{696, IPPROTO_TCP, SOCK_STREAM},
		{696, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(606, "rushd", 2, svc_606);
	static const struct service svc_607[] = {
		{697, IPPROTO_TCP, SOCK_STREAM},
		{697, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(607, "uuidgen", 2, svc_607);
	static const struct service svc_608[] = {
		{698, IPPROTO_TCP, SOCK_STREAM},
		{698, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(608, "olsr", 2, svc_608);
	static const struct service svc_609[] = {
		{699, IPPROTO_TCP, SOCK_STREAM},
		{699, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(609, "accessnetwork", 2, svc_609);
	static const struct service svc_610[] = {
		{700, IPPROTO_TCP, SOCK_STREAM},
		{700, IPPROTO_UDP, SOCK_DGRAM},
		{3044, IPPROTO_TCP, SOCK_STREAM},
		{3044, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(610, "epp", 4, svc_610);
	static const struct service svc_611[] = {
		{701, IPPROTO_TCP, SOCK_STREAM},
		{701, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(611, "lmp", 2, svc_611);
	static const struct service svc_612[] = {
		{702, IPPROTO_TCP, SOCK_STREAM},
		{702, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(612, "iris-beep", 2, svc_612);
	static const struct service svc_613[] = {
		{704, IPPROTO_TCP, SOCK_STREAM},
		{704, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(613, "elcsd", 2, svc_613);
	static const struct service svc_614[] = {
		{705, IPPROTO_TCP, SOCK_STREAM},
		{705, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(614, "agentx", 2, svc_614);
	static const struct service svc_615[] = {
		{706, IPPROTO_TCP, SOCK_STREAM},
		{706, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(615, "silc", 2, svc_615);
	static const struct service svc_616[] = {
		{707, IPPROTO_TCP, SOCK_STREAM},
		{707, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(616, "borland-dsj", 2, svc_616);
	static const struct service svc_617[] = {
		{709, IPPROTO_TCP, SOCK_STREAM},
		{709, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(617, "entrust-kmsh", 2, svc_617);
	static const struct service svc_618[] = {
		{710, IPPROTO_TCP, SOCK_STREAM},
		{710, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(618, "entrust-ash", 2, svc_618);
	static const struct service svc_619[] = {
		{711, IPPROTO_TCP, SOCK_STREAM},
		{711, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(619, "cisco-tdp", 2, svc_619);
	static const struct service svc_620[] = {
		{712, IPPROTO_TCP, SOCK_STREAM},
		{712, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(620, "tbrpf", 2, svc_620);
	static const struct service svc_621[] = {
		{713, IPPROTO_TCP, SOCK_STREAM},
		{713, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(621, "iris-xpc", 2, svc_621);
	static const struct service svc_622[] = {
		{714, IPPROTO_TCP, SOCK_STREAM},
		{714, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(622, "iris-xpcs", 2, svc_622);
	static const struct service svc_623[] = {
		{715, IPPROTO_TCP, SOCK_STREAM},
		{715, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(623, "iris-lwz", 2, svc_623);
	static const struct service svc_624[] = {
		{716, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(624, "pana", 1, svc_624);
	static const struct service svc_625[] = {
		{729, IPPROTO_TCP, SOCK_STREAM},
		{729, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(625, "netviewdm1", 2, svc_625);
	static const struct service svc_626[] = {
		{730, IPPROTO_TCP, SOCK_STREAM},
		{730, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(626, "netviewdm2", 2, svc_626);
	static const struct service svc_627[] = {
		{731, IPPROTO_TCP, SOCK_STREAM},
		{731, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(627, "netviewdm3", 2, svc_627);
	static const struct service svc_628[] = {
		{741, IPPROTO_TCP, SOCK_STREAM},
		{741, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(628, "netgw", 2, svc_628);
	static const struct service svc_629[] = {
		{742, IPPROTO_TCP, SOCK_STREAM},
		{742, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(629, "netrcs", 2, svc_629);
	static const struct service svc_630[] = {
		{744, IPPROTO_TCP, SOCK_STREAM},
		{744, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(630, "flexlm", 2, svc_630);
	static const struct service svc_631[] = {
		{747, IPPROTO_TCP, SOCK_STREAM},
		{747, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(631, "fujitsu-dev", 2, svc_631);
	static const struct service svc_632[] = {
		{748, IPPROTO_TCP, SOCK_STREAM},
		{748, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(632, "ris-cm", 2, svc_632);
	static const struct service svc_633[] = {
		{749, IPPROTO_TCP, SOCK_STREAM},
		{749, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(633, "kerberos-adm", 2, svc_633);
	static const struct service svc_634[] = {
		{750, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(634, "rfile", 1, svc_634);
	static const struct service svc_635[] = {
		{750, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(635, "loadav", 1, svc_635);
	static const struct service svc_636[] = {
		{750, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(636, "kerberos-iv", 1, svc_636);
	static const struct service svc_637[] = {
		{751, IPPROTO_TCP, SOCK_STREAM},
		{751, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(637, "pump", 2, svc_637);
	static const struct service svc_638[] = {
		{752, IPPROTO_TCP, SOCK_STREAM},
		{752, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(638, "qrh", 2, svc_638);
	static const struct service svc_639[] = {
		{753, IPPROTO_TCP, SOCK_STREAM},
		{753, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(639, "rrh", 2, svc_639);
	static const struct service svc_640[] = {
		{754, IPPROTO_TCP, SOCK_STREAM},
		{754, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(640, "tell", 2, svc_640);
	static const struct service svc_641[] = {
		{758, IPPROTO_TCP, SOCK_STREAM},
		{758, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(641, "nlogin", 2, svc_641);
	static const struct service svc_642[] = {
		{759, IPPROTO_TCP, SOCK_STREAM},
		{759, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(642, "con", 2, svc_642);
	static const struct service svc_643[] = {
		{760, IPPROTO_TCP, SOCK_STREAM},
		{760, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(643, "ns", 2, svc_643);
	static const struct service svc_644[] = {
		{761, IPPROTO_TCP, SOCK_STREAM},
		{761, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(644, "rxe", 2, svc_644);
	static const struct service svc_645[] = {
		{762, IPPROTO_TCP, SOCK_STREAM},
		{762, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(645, "quotad", 2, svc_645);
	static const struct service svc_646[] = {
		{763, IPPROTO_TCP, SOCK_STREAM},
		{763, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(646, "cycleserv", 2, svc_646);
	static const struct service svc_647[] = {
		{764, IPPROTO_TCP, SOCK_STREAM},
		{764, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(647, "omserv", 2, svc_647);
	static const struct service svc_648[] = {
		{765, IPPROTO_TCP, SOCK_STREAM},
		{765, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(648, "webster", 2, svc_648);
	static const struct service svc_649[] = {
		{767, IPPROTO_TCP, SOCK_STREAM},
		{767, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(649, "phonebook", 2, svc_649);
	static const struct service svc_650[] = {
		{769, IPPROTO_TCP, SOCK_STREAM},
		{769, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(650, "vid", 2, svc_650);
	static const struct service svc_651[] = {
		{770, IPPROTO_TCP, SOCK_STREAM},
		{770, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(651, "cadlock", 2, svc_651);
	static const struct service svc_652[] = {
		{771, IPPROTO_TCP, SOCK_STREAM},
		{771, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(652, "rtip", 2, svc_652);
	static const struct service svc_653[] = {
		{772, IPPROTO_TCP, SOCK_STREAM},
		{772, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(653, "cycleserv2", 2, svc_653);
	static const struct service svc_654[] = {
		{773, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(654, "submit", 1, svc_654);
	static const struct service svc_655[] = {
		{773, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(655, "notify", 1, svc_655);
	static const struct service svc_656[] = {
		{774, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(656, "rpasswd", 1, svc_656);
	static const struct service svc_657[] = {
		{774, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(657, "acmaint-dbd", 1, svc_657);
	static const struct service svc_658[] = {
		{775, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(658, "entomb", 1, svc_658);
	static const struct service svc_659[] = {
		{775, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(659, "acmaint-transd", 1, svc_659);
	static const struct service svc_660[] = {
		{776, IPPROTO_TCP, SOCK_STREAM},
		{776, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(660, "wpages", 2, svc_660);
	static const struct service svc_661[] = {
		{777, IPPROTO_TCP, SOCK_STREAM},
		{777, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(661, "multiling-http", 2, svc_661);
	static const struct service svc_662[] = {
		{780, IPPROTO_TCP, SOCK_STREAM},
		{780, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(662, "wpgs", 2, svc_662);
	static const struct service svc_663[] = {
		{800, IPPROTO_TCP, SOCK_STREAM},
		{800, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(663, "mdbs-daemon", 2, svc_663);
	static const struct service svc_664[] = {
		{801, IPPROTO_TCP, SOCK_STREAM},
		{801, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(664, "device", 2, svc_664);
	static const struct service svc_665[] = {
		{802, IPPROTO_TCP, SOCK_STREAM},
		{802, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(665, "mbap-s", 2, svc_665);
	static const struct service svc_666[] = {
		{810, IPPROTO_TCP, SOCK_STREAM},
		{810, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(666, "fcp-udp", 2, svc_666);
	static const struct service svc_667[] = {
		{828, IPPROTO_TCP, SOCK_STREAM},
		{828, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(667, "itm-mcell-s", 2, svc_667);
	static const struct service svc_668[] = {
		{829, IPPROTO_TCP, SOCK_STREAM},
		{829, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(668, "pkix-3-ca-ra", 2, svc_668);
	static const struct service svc_669[] = {
		{830, IPPROTO_TCP, SOCK_STREAM},
		{830, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(669, "netconf-ssh", 2, svc_669);
	static const struct service svc_670[] = {
		{831, IPPROTO_TCP, SOCK_STREAM},
		{831, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(670, "netconf-beep", 2, svc_670);
	static const struct service svc_671[] = {
		{832, IPPROTO_TCP, SOCK_STREAM},
		{832, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(671, "netconfsoaphttp", 2, svc_671);
	static const struct service svc_672[] = {
		{833, IPPROTO_TCP, SOCK_STREAM},
		{833, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(672, "netconfsoapbeep", 2, svc_672);
	static const struct service svc_673[] = {
		{847, IPPROTO_TCP, SOCK_STREAM},
		{847, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(673, "dhcp-failover2", 2, svc_673);
	static const struct service svc_674[] = {
		{848, IPPROTO_TCP, SOCK_STREAM},
		{848, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(674, "gdoi", 2, svc_674);
	static const struct service svc_675[] = {
		{853, IPPROTO_TCP, SOCK_STREAM},
		{853, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(675, "domain-s", 2, svc_675);
	static const struct service svc_676[] = {
		{854, IPPROTO_TCP, SOCK_STREAM},
		{854, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(676, "dlep", 2, svc_676);
	static const struct service svc_677[] = {
		{860, IPPROTO_TCP, SOCK_STREAM},
		{860, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(677, "iscsi", 2, svc_677);
	static const struct service svc_678[] = {
		{861, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(678, "owamp-control", 1, svc_678);
	static const struct service svc_679[] = {
		{861, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(679, "owamp-test", 1, svc_679);
	static const struct service svc_680[] = {
		{862, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(680, "twamp-control", 1, svc_680);
	static const struct service svc_681[] = {
		{862, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(681, "twamp-test", 1, svc_681);
	static const struct service svc_682[] = {
		{873, IPPROTO_TCP, SOCK_STREAM},
		{873, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(682, "rsync", 2, svc_682);
	static const struct service svc_683[] = {
		{886, IPPROTO_TCP, SOCK_STREAM},
		{886, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(683, "iclcnet-locate", 2, svc_683);
	static const struct service svc_684[] = {
		{887, IPPROTO_TCP, SOCK_STREAM},
		{887, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(684, "iclcnet-svinfo", 2, svc_684);
	static const struct service svc_685[] = {
		{888, IPPROTO_TCP, SOCK_STREAM},
		{888, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(685, "accessbuilder", 2, svc_685);
	static const struct service svc_686[] = {
		{888, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(686, "cddbp", 1, svc_686);
	static const struct service svc_687[] = {
		{900, IPPROTO_TCP, SOCK_STREAM},
		{900, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(687, "omginitialrefs", 2, svc_687);
	static const struct service svc_688[] = {
		{901, IPPROTO_TCP, SOCK_STREAM},
		{901, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(688, "smpnameres", 2, svc_688);
	static const struct service svc_689[] = {
		{902, IPPROTO_TCP, SOCK_STREAM},
		{902, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(689, "ideafarm-door", 2, svc_689);
	static const struct service svc_690[] = {
		{903, IPPROTO_TCP, SOCK_STREAM},
		{903, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(690, "ideafarm-panic", 2, svc_690);
	static const struct service svc_691[] = {
		{910, IPPROTO_TCP, SOCK_STREAM},
		{910, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(691, "kink", 2, svc_691);
	static const struct service svc_692[] = {
		{911, IPPROTO_TCP, SOCK_STREAM},
		{911, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(692, "xact-backup", 2, svc_692);
	static const struct service svc_693[] = {
		{912, IPPROTO_TCP, SOCK_STREAM},
		{912, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(693, "apex-mesh", 2, svc_693);
	static const struct service svc_694[] = {
		{913, IPPROTO_TCP, SOCK_STREAM},
		{913, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(694, "apex-edge", 2, svc_694);
	static const struct service svc_695[] = {
		{914, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(695, "rift-lies", 1, svc_695);
	static const struct service svc_696[] = {
		{915, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(696, "rift-ties", 1, svc_696);
	static const struct service svc_697[] = {
		{953, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(697, "rndc", 1, svc_697);
	static const struct service svc_698[] = {
		{989, IPPROTO_TCP, SOCK_STREAM},
		{989, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(698, "ftps-data", 2, svc_698);
	static const struct service svc_699[] = {
		{990, IPPROTO_TCP, SOCK_STREAM},
		{990, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(699, "ftps", 2, svc_699);
	static const struct service svc_700[] = {
		{991, IPPROTO_TCP, SOCK_STREAM},
		{991, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(700, "nas", 2, svc_700);
	static const struct service svc_701[] = {
		{992, IPPROTO_TCP, SOCK_STREAM},
		{992, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(701, "telnets", 2, svc_701);
	static const struct service svc_702[] = {
		{993, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(702, "imaps", 1, svc_702);
	static const struct service svc_703[] = {
		{995, IPPROTO_TCP, SOCK_STREAM},
		{995, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(703, "pop3s", 2, svc_703);
	static const struct service svc_704[] = {
		{996, IPPROTO_TCP, SOCK_STREAM},
		{996, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(704, "vsinet", 2, svc_704);
	static const struct service svc_705[] = {
		{997, IPPROTO_TCP, SOCK_STREAM},
		{997, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(705, "maitrd", 2, svc_705);
	static const struct service svc_706[] = {
		{998, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(706, "busboy", 1, svc_706);
	static const struct service svc_707[] = {
		{998, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(707, "puparp", 1, svc_707);
	static const struct service svc_708[] = {
		{999, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(708, "garcon", 1, svc_708);
	static const struct service svc_709[] = {
		{999, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(709, "applix", 1, svc_709);
	static const struct service svc_710[] = {
		{999, IPPROTO_TCP, SOCK_STREAM},
		{999, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(710, "puprouter", 2, svc_710);
	static const struct service svc_711[] = {
		{1000, IPPROTO_TCP, SOCK_STREAM},
		{1000, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(711, "cadlock2", 2, svc_711);
	static const struct service svc_712[] = {
		{1001, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(712, "webpush", 1, svc_712);
	static const struct service svc_713[] = {
		{1010, IPPROTO_TCP, SOCK_STREAM},
		{1010, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(713, "surf", 2, svc_713);
	static const struct service svc_714[] = {
		{1021, IPPROTO_TCP, SOCK_STREAM},
		{1021, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(714, "exp1", 2, svc_714);
	static const struct service svc_715[] = {
		{1022, IPPROTO_TCP, SOCK_STREAM},
		{1022, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(715, "exp2", 2, svc_715);
	static const struct service svc_716[] = {
		{1025, IPPROTO_TCP, SOCK_STREAM},
		{1025, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(716, "blackjack", 2, svc_716);
	static const struct service svc_717[] = {
		{1026, IPPROTO_TCP, SOCK_STREAM},
		{1026, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(717, "cap", 2, svc_717);
	static const struct service svc_718[] = {
		{1027, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(718, "6a44", 1, svc_718);
	static const struct service svc_719[] = {
		{1029, IPPROTO_TCP, SOCK_STREAM},
		{1029, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(719, "solid-mux", 2, svc_719);
	static const struct service svc_720[] = {
		{1033, IPPROTO_TCP, SOCK_STREAM},
		{1033, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(720, "netinfo-local", 2, svc_720);
	static const struct service svc_721[] = {
		{1034, IPPROTO_TCP, SOCK_STREAM},
		{1034, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(721, "activesync", 2, svc_721);
	static const struct service svc_722[] = {
		{1035, IPPROTO_TCP, SOCK_STREAM},
		{1035, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(722, "mxxrlogin", 2, svc_722);
	static const struct service svc_723[] = {
		{1036, IPPROTO_TCP, SOCK_STREAM},
		{1036, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(723, "nsstp", 2, svc_723);
	static const struct service svc_724[] = {
		{1037, IPPROTO_TCP, SOCK_STREAM},
		{1037, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(724, "ams", 2, svc_724);
	static const struct service svc_725[] = {
		{1038, IPPROTO_TCP, SOCK_STREAM},
		{1038, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(725, "mtqp", 2, svc_725);
	static const struct service svc_726[] = {
		{1039, IPPROTO_TCP, SOCK_STREAM},
		{1039, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(726, "sbl", 2, svc_726);
	static const struct service svc_727[] = {
		{1040, IPPROTO_TCP, SOCK_STREAM},
		{1040, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(727, "netarx", 2, svc_727);
	static const struct service svc_728[] = {
		{1041, IPPROTO_TCP, SOCK_STREAM},
		{1041, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(728, "danf-ak2", 2, svc_728);
	static const struct service svc_729[] = {
		{1042, IPPROTO_TCP, SOCK_STREAM},
		{1042, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(729, "afrog", 2, svc_729);
	static const struct service svc_730[] = {
		{1043, IPPROTO_TCP, SOCK_STREAM},
		{1043, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(730, "boinc-client", 2, svc_730);
	static const struct service svc_731[] = {
		{1044, IPPROTO_TCP, SOCK_STREAM},
		{1044, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(731, "dcutility", 2, svc_731);
	static const struct service svc_732[] = {
		{1045, IPPROTO_TCP, SOCK_STREAM},
		{1045, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(732, "fpitp", 2, svc_732);
	static const struct service svc_733[] = {
		{1046, IPPROTO_TCP, SOCK_STREAM},
		{1046, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(733, "wfremotertm", 2, svc_733);
	static const struct service svc_734[] = {
		{1047, IPPROTO_TCP, SOCK_STREAM},
		{1047, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(734, "neod1", 2, svc_734);
	static const struct service svc_735[] = {
		{1048, IPPROTO_TCP, SOCK_STREAM},
		{1048, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(735, "neod2", 2, svc_735);
	static const struct service svc_736[] = {
		{1049, IPPROTO_TCP, SOCK_STREAM},
		{1049, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(736, "td-postman", 2, svc_736);
	static const struct service svc_737[] = {
		{1050, IPPROTO_TCP, SOCK_STREAM},
		{1050, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(737, "cma", 2, svc_737);
	static const struct service svc_738[] = {
		{1051, IPPROTO_TCP, SOCK_STREAM},
		{1051, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(738, "optima-vnet", 2, svc_738);
	static const struct service svc_739[] = {
		{1052, IPPROTO_TCP, SOCK_STREAM},
		{1052, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(739, "ddt", 2, svc_739);
	static const struct service svc_740[] = {
		{1053, IPPROTO_TCP, SOCK_STREAM},
		{1053, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(740, "remote-as", 2, svc_740);
	static const struct service svc_741[] = {
		{1054, IPPROTO_TCP, SOCK_STREAM},
		{1054, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(741, "brvread", 2, svc_741);
	static const struct service svc_742[] = {
		{1055, IPPROTO_TCP, SOCK_STREAM},
		{1055, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(742, "ansyslmd", 2, svc_742);
	static const struct service svc_743[] = {
		{1056, IPPROTO_TCP, SOCK_STREAM},
		{1056, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(743, "vfo", 2, svc_743);
	static const struct service svc_744[] = {
		{1057, IPPROTO_TCP, SOCK_STREAM},
		{1057, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(744, "startron", 2, svc_744);
	static const struct service svc_745[] = {
		{1058, IPPROTO_TCP, SOCK_STREAM},
		{1058, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(745, "nim", 2, svc_745);
	static const struct service svc_746[] = {
		{1059, IPPROTO_TCP, SOCK_STREAM},
		{1059, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(746, "nimreg", 2, svc_746);
	static const struct service svc_747[] = {
		{1060, IPPROTO_TCP, SOCK_STREAM},
		{1060, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(747, "polestar", 2, svc_747);
	static const struct service svc_748[] = {
		{1061, IPPROTO_TCP, SOCK_STREAM},
		{1061, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(748, "kiosk", 2, svc_748);
	static const struct service svc_749[] = {
		{1062, IPPROTO_TCP, SOCK_STREAM},
		{1062, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(749, "veracity", 2, svc_749);
	static const struct service svc_750[] = {
		{1063, IPPROTO_TCP, SOCK_STREAM},
		{1063, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(750, "kyoceranetdev", 2, svc_750);
	static const struct service svc_751[] = {
		{1064, IPPROTO_TCP, SOCK_STREAM},
		{1064, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(751, "jstel", 2, svc_751);
	static const struct service svc_752[] = {
		{1065, IPPROTO_TCP, SOCK_STREAM},
		{1065, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(752, "syscomlan", 2, svc_752);
	static const struct service svc_753[] = {
		{1066, IPPROTO_TCP, SOCK_STREAM},
		{1066, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(753, "fpo-fns", 2, svc_753);
	static const struct service svc_754[] = {
		{1067, IPPROTO_TCP, SOCK_STREAM},
		{1067, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(754, "instl-boots", 2, svc_754);
	static const struct service svc_755[] = {
		{1068, IPPROTO_TCP, SOCK_STREAM},
		{1068, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(755, "instl-bootc", 2, svc_755);
	static const struct service svc_756[] = {
		{1069, IPPROTO_TCP, SOCK_STREAM},
		{1069, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(756, "cognex-insight", 2, svc_756);
	static const struct service svc_757[] = {
		{1070, IPPROTO_TCP, SOCK_STREAM},
		{1070, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(757, "gmrupdateserv", 2, svc_757);
	static const struct service svc_758[] = {
		{1071, IPPROTO_TCP, SOCK_STREAM},
		{1071, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(758, "bsquare-voip", 2, svc_758);
	static const struct service svc_759[] = {
		{1072, IPPROTO_TCP, SOCK_STREAM},
		{1072, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(759, "cardax", 2, svc_759);
	static const struct service svc_760[] = {
		{1073, IPPROTO_TCP, SOCK_STREAM},
		{1073, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(760, "bridgecontrol", 2, svc_760);
	static const struct service svc_761[] = {
		{1074, IPPROTO_TCP, SOCK_STREAM},
		{1074, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(761, "warmspotMgmt", 2, svc_761);
	static const struct service svc_762[] = {
		{1075, IPPROTO_TCP, SOCK_STREAM},
		{1075, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(762, "rdrmshc", 2, svc_762);
	static const struct service svc_763[] = {
		{1076, IPPROTO_TCP, SOCK_STREAM},
		{1076, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(763, "dab-sti-c", 2, svc_763);
	static const struct service svc_764[] = {
		{1077, IPPROTO_TCP, SOCK_STREAM},
		{1077, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(764, "imgames", 2, svc_764);
	static const struct service svc_765[] = {
		{1078, IPPROTO_TCP, SOCK_STREAM},
		{1078, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(765, "avocent-proxy", 2, svc_765);
	static const struct service svc_766[] = {
		{1079, IPPROTO_TCP, SOCK_STREAM},
		{1079, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(766, "asprovatalk", 2, svc_766);
	static const struct service svc_767[] = {
		{1080, IPPROTO_TCP, SOCK_STREAM},
		{1080, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(767, "socks", 2, svc_767);
	static const struct service svc_768[] = {
		{1081, IPPROTO_TCP, SOCK_STREAM},
		{1081, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(768, "pvuniwien", 2, svc_768);
	static const struct service svc_769[] = {
		{1082, IPPROTO_TCP, SOCK_STREAM},
		{1082, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(769, "amt-esd-prot", 2, svc_769);
	static const struct service svc_770[] = {
		{1083, IPPROTO_TCP, SOCK_STREAM},
		{1083, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(770, "ansoft-lm-1", 2, svc_770);
	static const struct service svc_771[] = {
		{1084, IPPROTO_TCP, SOCK_STREAM},
		{1084, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(771, "ansoft-lm-2", 2, svc_771);
	static const struct service svc_772[] = {
		{1085, IPPROTO_TCP, SOCK_STREAM},
		{1085, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(772, "webobjects", 2, svc_772);
	static const struct service svc_773[] = {
		{1086, IPPROTO_TCP, SOCK_STREAM},
		{1086, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(773, "cplscrambler-lg", 2, svc_773);
	static const struct service svc_774[] = {
		{1087, IPPROTO_TCP, SOCK_STREAM},
		{1087, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(774, "cplscrambler-in", 2, svc_774);
	static const struct service svc_775[] = {
		{1088, IPPROTO_TCP, SOCK_STREAM},
		{1088, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(775, "cplscrambler-al", 2, svc_775);
	static const struct service svc_776[] = {
		{1089, IPPROTO_TCP, SOCK_STREAM},
		{1089, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(776, "ff-annunc", 2, svc_776);
	static const struct service svc_777[] = {
		{1090, IPPROTO_TCP, SOCK_STREAM},
		{1090, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(777, "ff-fms", 2, svc_777);
	static const struct service svc_778[] = {
		{1091, IPPROTO_TCP, SOCK_STREAM},
		{1091, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(778, "ff-sm", 2, svc_778);
	static const struct service svc_779[] = {
		{1092, IPPROTO_TCP, SOCK_STREAM},
		{1092, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(779, "obrpd", 2, svc_779);
	static const struct service svc_780[] = {
		{1093, IPPROTO_TCP, SOCK_STREAM},
		{1093, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(780, "proofd", 2, svc_780);
	static const struct service svc_781[] = {
		{1094, IPPROTO_TCP, SOCK_STREAM},
		{1094, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(781, "rootd", 2, svc_781);
	static const struct service svc_782[] = {
		{1095, IPPROTO_TCP, SOCK_STREAM},
		{1095, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(782, "nicelink", 2, svc_782);
	static const struct service svc_783[] = {
		{1096, IPPROTO_TCP, SOCK_STREAM},
		{1096, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(783, "cnrprotocol", 2, svc_783);
	static const struct service svc_784[] = {
		{1097, IPPROTO_TCP, SOCK_STREAM},
		{1097, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(784, "sunclustermgr", 2, svc_784);
	static const struct service svc_785[] = {
		{1098, IPPROTO_TCP, SOCK_STREAM},
		{1098, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(785, "rmiactivation", 2, svc_785);
	static const struct service svc_786[] = {
		{1099, IPPROTO_TCP, SOCK_STREAM},
		{1099, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(786, "rmiregistry", 2, svc_786);
	static const struct service svc_787[] = {
		{1100, IPPROTO_TCP, SOCK_STREAM},
		{1100, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(787, "mctp", 2, svc_787);
	static const struct service svc_788[] = {
		{1101, IPPROTO_TCP, SOCK_STREAM},
		{1101, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(788, "pt2-discover", 2, svc_788);
	static const struct service svc_789[] = {
		{1102, IPPROTO_TCP, SOCK_STREAM},
		{1102, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(789, "adobeserver-1", 2, svc_789);
	static const struct service svc_790[] = {
		{1103, IPPROTO_TCP, SOCK_STREAM},
		{1103, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(790, "adobeserver-2", 2, svc_790);
	static const struct service svc_791[] = {
		{1104, IPPROTO_TCP, SOCK_STREAM},
		{1104, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(791, "xrl", 2, svc_791);
	static const struct service svc_792[] = {
		{1105, IPPROTO_TCP, SOCK_STREAM},
		{1105, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(792, "ftranhc", 2, svc_792);
	static const struct service svc_793[] = {
		{1106, IPPROTO_TCP, SOCK_STREAM},
		{1106, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(793, "isoipsigport-1", 2, svc_793);
	static const struct service svc_794[] = {
		{1107, IPPROTO_TCP, SOCK_STREAM},
		{1107, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(794, "isoipsigport-2", 2, svc_794);
	static const struct service svc_795[] = {
		{1108, IPPROTO_TCP, SOCK_STREAM},
		{1108, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(795, "ratio-adp", 2, svc_795);
	static const struct service svc_796[] = {
		{1110, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(796, "webadmstart", 1, svc_796);
	static const struct service svc_797[] = {
		{1110, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(797, "nfsd-keepalive", 1, svc_797);
	static const struct service svc_798[] = {
		{1111, IPPROTO_TCP, SOCK_STREAM},
		{1111, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(798, "lmsocialserver", 2, svc_798);
	static const struct service svc_799[] = {
		{1112, IPPROTO_TCP, SOCK_STREAM},
		{1112, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(799, "icp", 2, svc_799);
	static const struct service svc_800[] = {
		{1113, IPPROTO_TCP, SOCK_STREAM},
		{1113, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(800, "ltp-deepspace", 2, svc_800);
	static const struct service svc_801[] = {
		{1114, IPPROTO_TCP, SOCK_STREAM},
		{1114, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(801, "mini-sql", 2, svc_801);
	static const struct service svc_802[] = {
		{1115, IPPROTO_TCP, SOCK_STREAM},
		{1115, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(802, "ardus-trns", 2, svc_802);
	static const struct service svc_803[] = {
		{1116, IPPROTO_TCP, SOCK_STREAM},
		{1116, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(803, "ardus-cntl", 2, svc_803);
	static const struct service svc_804[] = {
		{1117, IPPROTO_TCP, SOCK_STREAM},
		{1117, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(804, "ardus-mtrns", 2, svc_804);
	static const struct service svc_805[] = {
		{1118, IPPROTO_TCP, SOCK_STREAM},
		{1118, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(805, "sacred", 2, svc_805);
	static const struct service svc_806[] = {
		{1119, IPPROTO_TCP, SOCK_STREAM},
		{1119, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(806, "bnetgame", 2, svc_806);
	static const struct service svc_807[] = {
		{1120, IPPROTO_TCP, SOCK_STREAM},
		{1120, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(807, "bnetfile", 2, svc_807);
	static const struct service svc_808[] = {
		{1121, IPPROTO_TCP, SOCK_STREAM},
		{1121, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(808, "rmpp", 2, svc_808);
	static const struct service svc_809[] = {
		{1122, IPPROTO_TCP, SOCK_STREAM},
		{1122, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(809, "availant-mgr", 2, svc_809);
	static const struct service svc_810[] = {
		{1123, IPPROTO_TCP, SOCK_STREAM},
		{1123, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(810, "murray", 2, svc_810);
	static const struct service svc_811[] = {
		{1124, IPPROTO_TCP, SOCK_STREAM},
		{1124, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(811, "hpvmmcontrol", 2, svc_811);
	static const struct service svc_812[] = {
		{1125, IPPROTO_TCP, SOCK_STREAM},
		{1125, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(812, "hpvmmagent", 2, svc_812);
	static const struct service svc_813[] = {
		{1126, IPPROTO_TCP, SOCK_STREAM},
		{1126, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(813, "hpvmmdata", 2, svc_813);
	static const struct service svc_814[] = {
		{1127, IPPROTO_TCP, SOCK_STREAM},
		{1127, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(814, "kwdb-commn", 2, svc_814);
	static const struct service svc_815[] = {
		{1128, IPPROTO_TCP, SOCK_STREAM},
		{1128, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(815, "saphostctrl", 2, svc_815);
	static const struct service svc_816[] = {
		{1129, IPPROTO_TCP, SOCK_STREAM},
		{1129, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(816, "saphostctrls", 2, svc_816);
	static const struct service svc_817[] = {
		{1130, IPPROTO_TCP, SOCK_STREAM},
		{1130, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(817, "casp", 2, svc_817);
	static const struct service svc_818[] = {
		{1131, IPPROTO_TCP, SOCK_STREAM},
		{1131, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(818, "caspssl", 2, svc_818);
	static const struct service svc_819[] = {
		{1132, IPPROTO_TCP, SOCK_STREAM},
		{1132, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(819, "kvm-via-ip", 2, svc_819);
	static const struct service svc_820[] = {
		{1133, IPPROTO_TCP, SOCK_STREAM},
		{1133, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(820, "dfn", 2, svc_820);
	static const struct service svc_821[] = {
		{1134, IPPROTO_TCP, SOCK_STREAM},
		{1134, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(821, "aplx", 2, svc_821);
	static const struct service svc_822[] = {
		{1135, IPPROTO_TCP, SOCK_STREAM},
		{1135, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(822, "omnivision", 2, svc_822);
	static const struct service svc_823[] = {
		{1136, IPPROTO_TCP, SOCK_STREAM},
		{1136, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(823, "hhb-gateway", 2, svc_823);
	static const struct service svc_824[] = {
		{1137, IPPROTO_TCP, SOCK_STREAM},
		{1137, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(824, "trim", 2, svc_824);
	static const struct service svc_825[] = {
		{1138, IPPROTO_TCP, SOCK_STREAM},
		{1138, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(825, "encrypted-admin", 2, svc_825);
	static const struct service svc_826[] = {
		{1139, IPPROTO_TCP, SOCK_STREAM},
		{1139, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(826, "evm", 2, svc_826);
	static const struct service svc_827[] = {
		{1140, IPPROTO_TCP, SOCK_STREAM},
		{1140, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(827, "autonoc", 2, svc_827);
	static const struct service svc_828[] = {
		{1141, IPPROTO_TCP, SOCK_STREAM},
		{1141, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(828, "mxomss", 2, svc_828);
	static const struct service svc_829[] = {
		{1142, IPPROTO_TCP, SOCK_STREAM},
		{1142, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(829, "edtools", 2, svc_829);
	static const struct service svc_830[] = {
		{1143, IPPROTO_TCP, SOCK_STREAM},
		{1143, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(830, "imyx", 2, svc_830);
	static const struct service svc_831[] = {
		{1144, IPPROTO_TCP, SOCK_STREAM},
		{1144, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(831, "fuscript", 2, svc_831);
	static const struct service svc_832[] = {
		{1145, IPPROTO_TCP, SOCK_STREAM},
		{1145, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(832, "x9-icue", 2, svc_832);
	static const struct service svc_833[] = {
		{1146, IPPROTO_TCP, SOCK_STREAM},
		{1146, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(833, "audit-transfer", 2, svc_833);
	static const struct service svc_834[] = {
		{1147, IPPROTO_TCP, SOCK_STREAM},
		{1147, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(834, "capioverlan", 2, svc_834);
	static const struct service svc_835[] = {
		{1148, IPPROTO_TCP, SOCK_STREAM},
		{1148, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(835, "elfiq-repl", 2, svc_835);
	static const struct service svc_836[] = {
		{1149, IPPROTO_TCP, SOCK_STREAM},
		{1149, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(836, "bvtsonar", 2, svc_836);
	static const struct service svc_837[] = {
		{1150, IPPROTO_TCP, SOCK_STREAM},
		{1150, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(837, "blaze", 2, svc_837);
	static const struct service svc_838[] = {
		{1151, IPPROTO_TCP, SOCK_STREAM},
		{1151, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(838, "unizensus", 2, svc_838);
	static const struct service svc_839[] = {
		{1152, IPPROTO_TCP, SOCK_STREAM},
		{1152, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(839, "winpoplanmess", 2, svc_839);
	static const struct service svc_840[] = {
		{1153, IPPROTO_TCP, SOCK_STREAM},
		{1153, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(840, "c1222-acse", 2, svc_840);
	static const struct service svc_841[] = {
		{1154, IPPROTO_TCP, SOCK_STREAM},
		{1154, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(841, "resacommunity", 2, svc_841);
	static const struct service svc_842[] = {
		{1155, IPPROTO_TCP, SOCK_STREAM},
		{1155, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(842, "nfa", 2, svc_842);
	static const struct service svc_843[] = {
		{1156, IPPROTO_TCP, SOCK_STREAM},
		{1156, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(843, "iascontrol-oms", 2, svc_843);
	static const struct service svc_844[] = {
		{1157, IPPROTO_TCP, SOCK_STREAM},
		{1157, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(844, "iascontrol", 2, svc_844);
	static const struct service svc_845[] = {
		{1158, IPPROTO_TCP, SOCK_STREAM},
		{1158, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(845, "dbcontrol-oms", 2, svc_845);
	static const struct service svc_846[] = {
		{1159, IPPROTO_TCP, SOCK_STREAM},
		{1159, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(846, "oracle-oms", 2, svc_846);
	static const struct service svc_847[] = {
		{1160, IPPROTO_TCP, SOCK_STREAM},
		{1160, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(847, "olsv", 2, svc_847);
	static const struct service svc_848[] = {
		{1161, IPPROTO_TCP, SOCK_STREAM},
		{1161, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(848, "health-polling", 2, svc_848);
	static const struct service svc_849[] = {
		{1162, IPPROTO_TCP, SOCK_STREAM},
		{1162, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(849, "health-trap", 2, svc_849);
	static const struct service svc_850[] = {
		{1163, IPPROTO_TCP, SOCK_STREAM},
		{1163, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(850, "sddp", 2, svc_850);
	static const struct service svc_851[] = {
		{1164, IPPROTO_TCP, SOCK_STREAM},
		{1164, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(851, "qsm-proxy", 2, svc_851);
	static const struct service svc_852[] = {
		{1165, IPPROTO_TCP, SOCK_STREAM},
		{1165, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(852, "qsm-gui", 2, svc_852);
	static const struct service svc_853[] = {
		{1166, IPPROTO_TCP, SOCK_STREAM},
		{1166, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(853, "qsm-remote", 2, svc_853);
	static const struct service svc_854[] = {
		{1167, IPPROTO_TCP, SOCK_STREAM},
		{1167, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(854, "cisco-ipsla", 2, svc_854);
	static const struct service svc_855[] = {
		{1168, IPPROTO_TCP, SOCK_STREAM},
		{1168, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(855, "vchat", 2, svc_855);
	static const struct service svc_856[] = {
		{1169, IPPROTO_TCP, SOCK_STREAM},
		{1169, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(856, "tripwire", 2, svc_856);
	static const struct service svc_857[] = {
		{1170, IPPROTO_TCP, SOCK_STREAM},
		{1170, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(857, "atc-lm", 2, svc_857);
	static const struct service svc_858[] = {
		{1171, IPPROTO_TCP, SOCK_STREAM},
		{1171, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(858, "atc-appserver", 2, svc_858);
	static const struct service svc_859[] = {
		{1172, IPPROTO_TCP, SOCK_STREAM},
		{1172, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(859, "dnap", 2, svc_859);
	static const struct service svc_860[] = {
		{1173, IPPROTO_TCP, SOCK_STREAM},
		{1173, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(860, "d-cinema-rrp", 2, svc_860);
	static const struct service svc_861[] = {
		{1174, IPPROTO_TCP, SOCK_STREAM},
		{1174, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(861, "fnet-remote-ui", 2, svc_861);
	static const struct service svc_862[] = {
		{1175, IPPROTO_TCP, SOCK_STREAM},
		{1175, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(862, "dossier", 2, svc_862);
	static const struct service svc_863[] = {
		{1176, IPPROTO_TCP, SOCK_STREAM},
		{1176, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(863, "indigo-server", 2, svc_863);
	static const struct service svc_864[] = {
		{1177, IPPROTO_TCP, SOCK_STREAM},
		{1177, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(864, "dkmessenger", 2, svc_864);
	static const struct service svc_865[] = {
		{1178, IPPROTO_TCP, SOCK_STREAM},
		{1178, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(865, "sgi-storman", 2, svc_865);
	static const struct service svc_866[] = {
		{1179, IPPROTO_TCP, SOCK_STREAM},
		{1179, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(866, "b2n", 2, svc_866);
	static const struct service svc_867[] = {
		{1180, IPPROTO_TCP, SOCK_STREAM},
		{1180, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(867, "mc-client", 2, svc_867);
	static const struct service svc_868[] = {
		{1181, IPPROTO_TCP, SOCK_STREAM},
		{1181, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(868, "3comnetman", 2, svc_868);
	static const struct service svc_869[] = {
		{1182, IPPROTO_TCP, SOCK_STREAM},
	};
	add_entry(869, "accelenet", 1, svc_869);
	static const struct service svc_870[] = {
		{1182, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(870, "accelenet-data", 1, svc_870);
	static const struct service svc_871[] = {
		{1183, IPPROTO_TCP, SOCK_STREAM},
		{1183, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(871, "llsurfup-http", 2, svc_871);
	static const struct service svc_872[] = {
		{1184, IPPROTO_TCP, SOCK_STREAM},
		{1184, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(872, "llsurfup-https", 2, svc_872);
	static const struct service svc_873[] = {
		{1185, IPPROTO_TCP, SOCK_STREAM},
		{1185, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(873, "catchpole", 2, svc_873);
	static const struct service svc_874[] = {
		{1186, IPPROTO_TCP, SOCK_STREAM},
		{1186, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(874, "mysql-cluster", 2, svc_874);
	static const struct service svc_875[] = {
		{1187, IPPROTO_TCP, SOCK_STREAM},
		{1187, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(875, "alias", 2, svc_875);
	static const struct service svc_876[] = {
		{1188, IPPROTO_TCP, SOCK_STREAM},
		{1188, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(876, "hp-webadmin", 2, svc_876);
	static const struct service svc_877[] = {
		{1189, IPPROTO_TCP, SOCK_STREAM},
		{1189, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(877, "unet", 2, svc_877);
	static const struct service svc_878[] = {
		{1190, IPPROTO_TCP, SOCK_STREAM},
		{1190, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(878, "commlinx-avl", 2, svc_878);
	static const struct service svc_879[] = {
		{1191, IPPROTO_TCP, SOCK_STREAM},
		{1191, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(879, "gpfs", 2, svc_879);
	static const struct service svc_880[] = {
		{1192, IPPROTO_TCP, SOCK_STREAM},
		{1192, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(880, "caids-sensor", 2, svc_880);
	static const struct service svc_881[] = {
		{1193, IPPROTO_TCP, SOCK_STREAM},
		{1193, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(881, "fiveacross", 2, svc_881);
	static const struct service svc_882[] = {
		{1194, IPPROTO_TCP, SOCK_STREAM},
		{1194, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(882, "openvpn", 2, svc_882);
	static const struct service svc_883[] = {
		{1195, IPPROTO_TCP, SOCK_STREAM},
		{1195, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(883, "rsf-1", 2, svc_883);
	static const struct service svc_884[] = {
		{1196, IPPROTO_TCP, SOCK_STREAM},
		{1196, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(884, "netmagic", 2, svc_884);
	static const struct service svc_885[] = {
		{1197, IPPROTO_TCP, SOCK_STREAM},
		{1197, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(885, "carrius-rshell", 2, svc_885);
	static const struct service svc_886[] = {
		{1198, IPPROTO_TCP, SOCK_STREAM},
		{1198, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(886, "cajo-discovery", 2, svc_886);
	static const struct service svc_887[] = {
		{1199, IPPROTO_TCP, SOCK_STREAM},
		{1199, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(887, "dmidi", 2, svc_887);
	static const struct service svc_888[] = {
		{1200, IPPROTO_TCP, SOCK_STREAM},
		{1200, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(888, "scol", 2, svc_888);
	static const struct service svc_889[] = {
		{1201, IPPROTO_TCP, SOCK_STREAM},
		{1201, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(889, "nucleus-sand", 2, svc_889);
	static const struct service svc_890[] = {
		{1202, IPPROTO_TCP, SOCK_STREAM},
		{1202, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(890, "caiccipc", 2, svc_890);
	static const struct service svc_891[] = {
		{1203, IPPROTO_TCP, SOCK_STREAM},
		{1203, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(891, "ssslic-mgr", 2, svc_891);
	static const struct service svc_892[] = {
		{1204, IPPROTO_TCP, SOCK_STREAM},
		{1204, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(892, "ssslog-mgr", 2, svc_892);
	static const struct service svc_893[] = {
		{1205, IPPROTO_TCP, SOCK_STREAM},
		{1205, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(893, "accord-mgc", 2, svc_893);
	static const struct service svc_894[] = {
		{1206, IPPROTO_TCP, SOCK_STREAM},
		{1206, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(894, "anthony-data", 2, svc_894);
	static const struct service svc_895[] = {
		{1207, IPPROTO_TCP, SOCK_STREAM},
		{1207, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(895, "metasage", 2, svc_895);
	static const struct service svc_896[] = {
		{1208, IPPROTO_TCP, SOCK_STREAM},
		{1208, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(896, "seagull-ais", 2, svc_896);
	static const struct service svc_897[] = {
		{1209, IPPROTO_TCP, SOCK_STREAM},
		{1209, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(897, "ipcd3", 2, svc_897);
	static const struct service svc_898[] = {
		{1210, IPPROTO_TCP, SOCK_STREAM},
		{1210, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(898, "eoss", 2, svc_898);
	static const struct service svc_899[] = {
		{1211, IPPROTO_TCP, SOCK_STREAM},
		{1211, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(899, "groove-dpp", 2, svc_899);
	static const struct service svc_900[] = {
		{1212, IPPROTO_TCP, SOCK_STREAM},
		{1212, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(900, "lupa", 2, svc_900);
	static const struct service svc_901[] = {
		{1213, IPPROTO_TCP, SOCK_STREAM},
		{1213, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(901, "mpc-lifenet", 2, svc_901);
	static const struct service svc_902[] = {
		{1214, IPPROTO_TCP, SOCK_STREAM},
		{1214, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(902, "kazaa", 2, svc_902);
	static const struct service svc_903[] = {
		{1215, IPPROTO_TCP, SOCK_STREAM},
		{1215, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(903, "scanstat-1", 2, svc_903);
	static const struct service svc_904[] = {
		{1216, IPPROTO_TCP, SOCK_STREAM},
		{1216, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(904, "etebac5", 2, svc_904);
	static const struct service svc_905[] = {
		{1217, IPPROTO_TCP, SOCK_STREAM},
		{1217, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(905, "hpss-ndapi", 2, svc_905);
	static const struct service svc_906[] = {
		{1218, IPPROTO_TCP, SOCK_STREAM},
		{1218, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(906, "aeroflight-ads", 2, svc_906);
	static const struct service svc_907[] = {
		{1219, IPPROTO_TCP, SOCK_STREAM},
		{1219, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(907, "aeroflight-ret", 2, svc_907);
	static const struct service svc_908[] = {
		{1220, IPPROTO_TCP, SOCK_STREAM},
		{1220, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(908, "qt-serveradmin", 2, svc_908);
	static const struct service svc_909[] = {
		{1221, IPPROTO_TCP, SOCK_STREAM},
		{1221, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(909, "sweetware-apps", 2, svc_909);
	static const struct service svc_910[] = {
		{1222, IPPROTO_TCP, SOCK_STREAM},
		{1222, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(910, "nerv", 2, svc_910);
	static const struct service svc_911[] = {
		{1223, IPPROTO_TCP, SOCK_STREAM},
		{1223, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(911, "tgp", 2, svc_911);
	static const struct service svc_912[] = {
		{1224, IPPROTO_TCP, SOCK_STREAM},
		{1224, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(912, "vpnz", 2, svc_912);
	static const struct service svc_913[] = {
		{1225, IPPROTO_TCP, SOCK_STREAM},
		{1225, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(913, "slinkysearch", 2, svc_913);
	static const struct service svc_914[] = {
		{1226, IPPROTO_TCP, SOCK_STREAM},
		{1226, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(914, "stgxfws", 2, svc_914);
	static const struct service svc_915[] = {
		{1227, IPPROTO_TCP, SOCK_STREAM},
		{1227, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(915, "dns2go", 2, svc_915);
	static const struct service svc_916[] = {
		{1228, IPPROTO_TCP, SOCK_STREAM},
		{1228, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(916, "florence", 2, svc_916);
	static const struct service svc_917[] = {
		{1229, IPPROTO_TCP, SOCK_STREAM},
		{1229, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(917, "zented", 2, svc_917);
	static const struct service svc_918[] = {
		{1230, IPPROTO_TCP, SOCK_STREAM},
		{1230, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(918, "periscope", 2, svc_918);
	static const struct service svc_919[] = {
		{1231, IPPROTO_TCP, SOCK_STREAM},
		{1231, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(919, "menandmice-lpm", 2, svc_919);
	static const struct service svc_920[] = {
		{1232, IPPROTO_TCP, SOCK_STREAM},
		{1232, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(920, "first-defense", 2, svc_920);
	static const struct service svc_921[] = {
		{1233, IPPROTO_TCP, SOCK_STREAM},
		{1233, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(921, "univ-appserver", 2, svc_921);
	static const struct service svc_922[] = {
		{1234, IPPROTO_TCP, SOCK_STREAM},
		{1234, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(922, "search-agent", 2, svc_922);
	static const struct service svc_923[] = {
		{1235, IPPROTO_TCP, SOCK_STREAM},
		{1235, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(923, "mosaicsyssvc1", 2, svc_923);
	static const struct service svc_924[] = {
		{1236, IPPROTO_TCP, SOCK_STREAM},
		{1236, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(924, "bvcontrol", 2, svc_924);
	static const struct service svc_925[] = {
		{1237, IPPROTO_TCP, SOCK_STREAM},
		{1237, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(925, "tsdos390", 2, svc_925);
	static const struct service svc_926[] = {
		{1238, IPPROTO_TCP, SOCK_STREAM},
		{1238, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(926, "hacl-qs", 2, svc_926);
	static const struct service svc_927[] = {
		{1239, IPPROTO_TCP, SOCK_STREAM},
		{1239, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(927, "nmsd", 2, svc_927);
	static const struct service svc_928[] = {
		{1240, IPPROTO_TCP, SOCK_STREAM},
		{1240, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(928, "instantia", 2, svc_928);
	static const struct service svc_929[] = {
		{1241, IPPROTO_TCP, SOCK_STREAM},
		{1241, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(929, "nessus", 2, svc_929);
	static const struct service svc_930[] = {
		{1242, IPPROTO_TCP, SOCK_STREAM},
		{1242, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(930, "nmasoverip", 2, svc_930);
	static const struct service svc_931[] = {
		{1243, IPPROTO_TCP, SOCK_STREAM},
		{1243, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(931, "serialgateway", 2, svc_931);
	static const struct service svc_932[] = {
		{1244, IPPROTO_TCP, SOCK_STREAM},
		{1244, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(932, "isbconference1", 2, svc_932);
	static const struct service svc_933[] = {
		{1245, IPPROTO_TCP, SOCK_STREAM},
		{1245, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(933, "isbconference2", 2, svc_933);
	static const struct service svc_934[] = {
		{1246, IPPROTO_TCP, SOCK_STREAM},
		{1246, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(934, "payrouter", 2, svc_934);
	static const struct service svc_935[] = {
		{1247, IPPROTO_TCP, SOCK_STREAM},
		{1247, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(935, "visionpyramid", 2, svc_935);
	static const struct service svc_936[] = {
		{1248, IPPROTO_TCP, SOCK_STREAM},
		{1248, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(936, "hermes", 2, svc_936);
	static const struct service svc_937[] = {
		{1249, IPPROTO_TCP, SOCK_STREAM},
		{1249, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(937, "mesavistaco", 2, svc_937);
	static const struct service svc_938[] = {
		{1250, IPPROTO_TCP, SOCK_STREAM},
		{1250, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(938, "swldy-sias", 2, svc_938);
	static const struct service svc_939[] = {
		{1251, IPPROTO_TCP, SOCK_STREAM},
		{1251, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(939, "servergraph", 2, svc_939);
	static const struct service svc_940[] = {
		{1252, IPPROTO_TCP, SOCK_STREAM},
		{1252, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(940, "bspne-pcc", 2, svc_940);
	static const struct service svc_941[] = {
		{1253, IPPROTO_TCP, SOCK_STREAM},
		{1253, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(941, "q55-pcc", 2, svc_941);
	static const struct service svc_942[] = {
		{1254, IPPROTO_TCP, SOCK_STREAM},
		{1254, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(942, "de-noc", 2, svc_942);
	static const struct service svc_943[] = {
		{1255, IPPROTO_TCP, SOCK_STREAM},
		{1255, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(943, "de-cache-query", 2, svc_943);
	static const struct service svc_944[] = {
		{1256, IPPROTO_TCP, SOCK_STREAM},
		{1256, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(944, "de-server", 2, svc_944);
	static const struct service svc_945[] = {
		{1257, IPPROTO_TCP, SOCK_STREAM},
		{1257, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(945, "shockwave2", 2, svc_945);
	static const struct service svc_946[] = {
		{1258, IPPROTO_TCP, SOCK_STREAM},
		{1258, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(946, "opennl", 2, svc_946);
	static const struct service svc_947[] = {
		{1259, IPPROTO_TCP, SOCK_STREAM},
		{1259, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(947, "opennl-voice", 2, svc_947);
	static const struct service svc_948[] = {
		{1260, IPPROTO_TCP, SOCK_STREAM},
		{1260, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(948, "ibm-ssd", 2, svc_948);
	static const struct service svc_949[] = {
		{1261, IPPROTO_TCP, SOCK_STREAM},
		{1261, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(949, "mpshrsv", 2, svc_949);
	static const struct service svc_950[] = {
		{1262, IPPROTO_TCP, SOCK_STREAM},
		{1262, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(950, "qnts-orb", 2, svc_950);
	static const struct service svc_951[] = {
		{1263, IPPROTO_TCP, SOCK_STREAM},
		{1263, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(951, "dka", 2, svc_951);
	static const struct service svc_952[] = {
		{1264, IPPROTO_TCP, SOCK_STREAM},
		{1264, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(952, "prat", 2, svc_952);
	static const struct service svc_953[] = {
		{1265, IPPROTO_TCP, SOCK_STREAM},
		{1265, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(953, "dssiapi", 2, svc_953);
	static const struct service svc_954[] = {
		{1266, IPPROTO_TCP, SOCK_STREAM},
		{1266, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(954, "dellpwrappks", 2, svc_954);
	static const struct service svc_955[] = {
		{1267, IPPROTO_TCP, SOCK_STREAM},
		{1267, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(955, "epc", 2, svc_955);
	static const struct service svc_956[] = {
		{1268, IPPROTO_TCP, SOCK_STREAM},
		{1268, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(956, "propel-msgsys", 2, svc_956);
	static const struct service svc_957[] = {
		{1269, IPPROTO_TCP, SOCK_STREAM},
		{1269, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(957, "watilapp", 2, svc_957);
	static const struct service svc_958[] = {
		{1270, IPPROTO_TCP, SOCK_STREAM},
		{1270, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(958, "opsmgr", 2, svc_958);
	static const struct service svc_959[] = {
		{1271, IPPROTO_TCP, SOCK_STREAM},
		{1271, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(959, "excw", 2, svc_959);
	static const struct service svc_960[] = {
		{1272, IPPROTO_TCP, SOCK_STREAM},
		{1272, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(960, "cspmlockmgr", 2, svc_960);
	static const struct service svc_961[] = {
		{1273, IPPROTO_TCP, SOCK_STREAM},
		{1273, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(961, "emc-gateway", 2, svc_961);
	static const struct service svc_962[] = {
		{1274, IPPROTO_TCP, SOCK_STREAM},
		{1274, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(962, "t1distproc", 2, svc_962);
	static const struct service svc_963[] = {
		{1275, IPPROTO_TCP, SOCK_STREAM},
		{1275, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(963, "ivcollector", 2, svc_963);
	static const struct service svc_964[] = {
		{1277, IPPROTO_TCP, SOCK_STREAM},
		{1277, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(964, "miva-mqs", 2, svc_964);
	static const struct service svc_965[] = {
		{1278, IPPROTO_TCP, SOCK_STREAM},
		{1278, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(965, "dellwebadmin-1", 2, svc_965);
	static const struct service svc_966[] = {
		{1279, IPPROTO_TCP, SOCK_STREAM},
		{1279, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(966, "dellwebadmin-2", 2, svc_966);
	static const struct service svc_967[] = {
		{1280, IPPROTO_TCP, SOCK_STREAM},
		{1280, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(967, "pictrography", 2, svc_967);
	static const struct service svc_968[] = {
		{1281, IPPROTO_TCP, SOCK_STREAM},
		{1281, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(968, "healthd", 2, svc_968);
	static const struct service svc_969[] = {
		{1282, IPPROTO_TCP, SOCK_STREAM},
		{1282, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(969, "emperion", 2, svc_969);
	static const struct service svc_970[] = {
		{1283, IPPROTO_TCP, SOCK_STREAM},
		{1283, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(970, "productinfo", 2, svc_970);
	static const struct service svc_971[] = {
		{1284, IPPROTO_TCP, SOCK_STREAM},
		{1284, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(971, "iee-qfx", 2, svc_971);
	static const struct service svc_972[] = {
		{1285, IPPROTO_TCP, SOCK_STREAM},
		{1285, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(972, "neoiface", 2, svc_972);
	static const struct service svc_973[] = {
		{1286, IPPROTO_TCP, SOCK_STREAM},
		{1286, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(973, "netuitive", 2, svc_973);
	static const struct service svc_974[] = {
		{1287, IPPROTO_TCP, SOCK_STREAM},
		{1287, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(974, "routematch", 2, svc_974);
	static const struct service svc_975[] = {
		{1288, IPPROTO_TCP, SOCK_STREAM},
		{1288, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(975, "navbuddy", 2, svc_975);
	static const struct service svc_976[] = {
		{1289, IPPROTO_TCP, SOCK_STREAM},
		{1289, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(976, "jwalkserver", 2, svc_976);
	static const struct service svc_977[] = {
		{1290, IPPROTO_TCP, SOCK_STREAM},
		{1290, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(977, "winjaserver", 2, svc_977);
	static const struct service svc_978[] = {
		{1291, IPPROTO_TCP, SOCK_STREAM},
		{1291, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(978, "seagulllms", 2, svc_978);
	static const struct service svc_979[] = {
		{1292, IPPROTO_TCP, SOCK_STREAM},
		{1292, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(979, "dsdn", 2, svc_979);
	static const struct service svc_980[] = {
		{1293, IPPROTO_TCP, SOCK_STREAM},
		{1293, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(980, "pkt-krb-ipsec", 2, svc_980);
	static const struct service svc_981[] = {
		{1294, IPPROTO_TCP, SOCK_STREAM},
		{1294, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(981, "cmmdriver", 2, svc_981);
	static const struct service svc_982[] = {
		{1295, IPPROTO_TCP, SOCK_STREAM},
		{1295, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(982, "ehtp", 2, svc_982);
	static const struct service svc_983[] = {
		{1296, IPPROTO_TCP, SOCK_STREAM},
		{1296, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(983, "dproxy", 2, svc_983);
	static const struct service svc_984[] = {
		{1297, IPPROTO_TCP, SOCK_STREAM},
		{1297, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(984, "sdproxy", 2, svc_984);
	static const struct service svc_985[] = {
		{1298, IPPROTO_TCP, SOCK_STREAM},
		{1298, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(985, "lpcp", 2, svc_985);
	static const struct service svc_986[] = {
		{1299, IPPROTO_TCP, SOCK_STREAM},
		{1299, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(986, "hp-sci", 2, svc_986);
	static const struct service svc_987[] = {
		{1300, IPPROTO_TCP, SOCK_STREAM},
		{1300, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(987, "h323hostcallsc", 2, svc_987);
	static const struct service svc_988[] = {
		{1303, IPPROTO_TCP, SOCK_STREAM},
		{1303, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(988, "sftsrv", 2, svc_988);
	static const struct service svc_989[] = {
		{1304, IPPROTO_TCP, SOCK_STREAM},
		{1304, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(989, "boomerang", 2, svc_989);
	static const struct service svc_990[] = {
		{1305, IPPROTO_TCP, SOCK_STREAM},
		{1305, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(990, "pe-mike", 2, svc_990);
	static const struct service svc_991[] = {
		{1306, IPPROTO_TCP, SOCK_STREAM},
		{1306, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(991, "re-conn-proto", 2, svc_991);
	static const struct service svc_992[] = {
		{1307, IPPROTO_TCP, SOCK_STREAM},
		{1307, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(992, "pacmand", 2, svc_992);
	static const struct service svc_993[] = {
		{1308, IPPROTO_TCP, SOCK_STREAM},
		{1308, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(993, "odsi", 2, svc_993);
	static const struct service svc_994[] = {
		{1309, IPPROTO_TCP, SOCK_STREAM},
		{1309, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(994, "jtag-server", 2, svc_994);
	static const struct service svc_995[] = {
		{1310, IPPROTO_TCP, SOCK_STREAM},
		{1310, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(995, "husky", 2, svc_995);
	static const struct service svc_996[] = {
		{1311, IPPROTO_TCP, SOCK_STREAM},
		{1311, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(996, "rxmon", 2, svc_996);
	static const struct service svc_997[] = {
		{1312, IPPROTO_TCP, SOCK_STREAM},
		{1312, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(997, "sti-envision", 2, svc_997);
	static const struct service svc_998[] = {
		{1313, IPPROTO_TCP, SOCK_STREAM},
		{1313, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(998, "bmc-patroldb", 2, svc_998);
	static const struct service svc_999[] = {
		{1314, IPPROTO_TCP, SOCK_STREAM},
		{1314, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(999, "pdps", 2, svc_999);
	static const struct service svc_1000[] = {
		{1315, IPPROTO_TCP, SOCK_STREAM},
		{1315, IPPROTO_UDP, SOCK_DGRAM},
	};
	add_entry(1000, "els", 2, svc_1000);
	services_ready = 1;
	services_lock_release(&old, saved);
}
