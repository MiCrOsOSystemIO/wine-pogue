'use strict';
/* the web engine's own texts, made by scripts/texts.py from i18n/*.po: change those */
const TEXTS = {
 "mi": {
  "This page can’t be reached": "Kāore e taea te toro tēnei whārangi",
  "Its address could not be found.": "Kāore i kitea tōna wāhitau.",
  "There is no internet connection.": "Kāore he tūhononga ipurangi.",
  "It refused the connection.": "I whakakāhore ia i te tūhononga.",
  "It took too long to answer.": "I roa rawa te tatari ki tāna whakautu.",
  "Its certificate is not valid, so the connection isn’t private.": "Kāore e mana ana tōna tiwhikete, nō reira kāore te tūhononga i te tūmataiti.",
  "Something went wrong while loading it.": "I raru te utanga mai."
 },
 "zh-CN": {
  "This page can’t be reached": "无法访问此页面",
  "Its address could not be found.": "找不到它的地址。",
  "There is no internet connection.": "没有互联网连接。",
  "It refused the connection.": "它拒绝了连接。",
  "It took too long to answer.": "它的响应时间过长。",
  "Its certificate is not valid, so the connection isn’t private.": "它的证书无效，因此连接不是私密的。",
  "Something went wrong while loading it.": "加载时出了问题。"
 },
 "zh-TW": {
  "This page can’t be reached": "無法連上此頁面",
  "Its address could not be found.": "找不到它的位址。",
  "There is no internet connection.": "沒有網際網路連線。",
  "It refused the connection.": "它拒絕了連線。",
  "It took too long to answer.": "它的回應時間過長。",
  "Its certificate is not valid, so the connection isn’t private.": "它的憑證無效，因此連線不是私人連線。",
  "Something went wrong while loading it.": "載入時發生問題。"
 },
 "fr": {
  "This page can’t be reached": "Cette page est inaccessible",
  "Its address could not be found.": "Son adresse est introuvable.",
  "There is no internet connection.": "Il n'y a pas de connexion Internet.",
  "It refused the connection.": "La connexion a été refusée.",
  "It took too long to answer.": "La réponse a pris trop de temps.",
  "Its certificate is not valid, so the connection isn’t private.": "Son certificat n'est pas valide : la connexion n'est donc pas privée.",
  "Something went wrong while loading it.": "Un problème est survenu pendant le chargement."
 },
 "ru": {
  "This page can’t be reached": "Не удаётся открыть эту страницу",
  "Its address could not be found.": "Не удалось найти её адрес.",
  "There is no internet connection.": "Нет подключения к интернету.",
  "It refused the connection.": "В подключении отказано.",
  "It took too long to answer.": "Ответа пришлось ждать слишком долго.",
  "Its certificate is not valid, so the connection isn’t private.": "Сертификат недействителен, поэтому подключение не защищено.",
  "Something went wrong while loading it.": "При загрузке что-то пошло не так."
 },
 "es": {
  "This page can’t be reached": "No se puede acceder a esta página",
  "Its address could not be found.": "No se encontró su dirección.",
  "There is no internet connection.": "No hay conexión a internet.",
  "It refused the connection.": "Rechazó la conexión.",
  "It took too long to answer.": "Tardó demasiado en responder.",
  "Its certificate is not valid, so the connection isn’t private.": "Su certificado no es válido, así que la conexión no es privada.",
  "Something went wrong while loading it.": "Algo salió mal al cargarla."
 },
 "pt-BR": {
  "This page can’t be reached": "Não é possível acessar esta página",
  "Its address could not be found.": "O endereço dela não foi encontrado.",
  "There is no internet connection.": "Não há conexão com a internet.",
  "It refused the connection.": "A conexão foi recusada.",
  "It took too long to answer.": "A resposta demorou demais.",
  "Its certificate is not valid, so the connection isn’t private.": "O certificado dela não é válido, então a conexão não é privada.",
  "Something went wrong while loading it.": "Algo deu errado ao carregá-la."
 },
 "de": {
  "This page can’t be reached": "Diese Seite ist nicht erreichbar",
  "Its address could not be found.": "Die Adresse der Seite wurde nicht gefunden.",
  "There is no internet connection.": "Es besteht keine Internetverbindung.",
  "It refused the connection.": "Die Verbindung wurde abgelehnt.",
  "It took too long to answer.": "Die Antwort hat zu lange gedauert.",
  "Its certificate is not valid, so the connection isn’t private.": "Das Zertifikat der Seite ist ungültig, daher ist die Verbindung nicht privat.",
  "Something went wrong while loading it.": "Beim Laden ist etwas schiefgegangen."
 },
 "ja": {
  "This page can’t be reached": "このページにアクセスできません",
  "Its address could not be found.": "アドレスが見つかりませんでした。",
  "There is no internet connection.": "インターネットに接続されていません。",
  "It refused the connection.": "接続が拒否されました。",
  "It took too long to answer.": "応答に時間がかかりすぎました。",
  "Its certificate is not valid, so the connection isn’t private.": "証明書が有効でないため、この接続は保護されていません。",
  "Something went wrong while loading it.": "読み込み中に問題が発生しました。"
 },
 "ko": {
  "This page can’t be reached": "이 페이지에 연결할 수 없습니다",
  "Its address could not be found.": "주소를 찾지 못했습니다.",
  "There is no internet connection.": "인터넷에 연결되어 있지 않습니다.",
  "It refused the connection.": "연결을 거부했습니다.",
  "It took too long to answer.": "응답 시간이 너무 깁니다.",
  "Its certificate is not valid, so the connection isn’t private.": "인증서가 유효하지 않아 연결이 비공개로 보호되지 않습니다.",
  "Something went wrong while loading it.": "불러오는 중 문제가 발생했습니다."
 },
 "it": {
  "This page can’t be reached": "Impossibile raggiungere questa pagina",
  "Its address could not be found.": "Il suo indirizzo non è stato trovato.",
  "There is no internet connection.": "Non c'è connessione a Internet.",
  "It refused the connection.": "La connessione è stata rifiutata.",
  "It took too long to answer.": "La risposta ha richiesto troppo tempo.",
  "Its certificate is not valid, so the connection isn’t private.": "Il suo certificato non è valido, quindi la connessione non è privata.",
  "Something went wrong while loading it.": "Qualcosa è andato storto durante il caricamento."
 },
 "pl": {
  "This page can’t be reached": "Nie można otworzyć tej strony",
  "Its address could not be found.": "Nie znaleziono jej adresu.",
  "There is no internet connection.": "Brak połączenia z internetem.",
  "It refused the connection.": "Połączenie zostało odrzucone.",
  "It took too long to answer.": "Oczekiwanie na odpowiedź trwało zbyt długo.",
  "Its certificate is not valid, so the connection isn’t private.": "Certyfikat jest nieprawidłowy, więc połączenie nie jest prywatne.",
  "Something went wrong while loading it.": "Podczas wczytywania coś poszło nie tak."
 },
 "uk": {
  "This page can’t be reached": "Не вдається відкрити цю сторінку",
  "Its address could not be found.": "Не вдалося знайти її адресу.",
  "There is no internet connection.": "Немає з'єднання з інтернетом.",
  "It refused the connection.": "У з'єднанні відмовлено.",
  "It took too long to answer.": "Відповіді довелося чекати надто довго.",
  "Its certificate is not valid, so the connection isn’t private.": "Сертифікат недійсний, тому з'єднання не захищене.",
  "Something went wrong while loading it.": "Під час завантаження щось пішло не так."
 },
 "tr": {
  "This page can’t be reached": "Bu sayfaya ulaşılamıyor",
  "Its address could not be found.": "Adresi bulunamadı.",
  "There is no internet connection.": "İnternet bağlantısı yok.",
  "It refused the connection.": "Bağlantıyı reddetti.",
  "It took too long to answer.": "Yanıt vermesi çok uzun sürdü.",
  "Its certificate is not valid, so the connection isn’t private.": "Sertifikası geçerli değil, bu yüzden bağlantı gizli değil.",
  "Something went wrong while loading it.": "Yüklenirken bir sorun oluştu."
 },
 "hi": {
  "This page can’t be reached": "इस पेज तक नहीं पहुँचा जा सका",
  "Its address could not be found.": "इसका पता नहीं मिला.",
  "There is no internet connection.": "इंटरनेट कनेक्शन नहीं है.",
  "It refused the connection.": "इसने कनेक्शन अस्वीकार कर दिया.",
  "It took too long to answer.": "जवाब आने में बहुत देर लगी.",
  "Its certificate is not valid, so the connection isn’t private.": "इसका सर्टिफ़िकेट मान्य नहीं है, इसलिए कनेक्शन निजी नहीं है.",
  "Something went wrong while loading it.": "इसे लोड करते समय कुछ गड़बड़ हुई."
 },
 "id": {
  "This page can’t be reached": "Halaman ini tidak bisa dijangkau",
  "Its address could not be found.": "Alamatnya tidak ditemukan.",
  "There is no internet connection.": "Tidak ada koneksi internet.",
  "It refused the connection.": "Koneksi ditolak.",
  "It took too long to answer.": "Terlalu lama menjawab.",
  "Its certificate is not valid, so the connection isn’t private.": "Sertifikatnya tidak valid, jadi koneksi ini tidak privat.",
  "Something went wrong while loading it.": "Terjadi masalah saat memuatnya."
 },
 "vi": {
  "This page can’t be reached": "Không thể truy cập trang này",
  "Its address could not be found.": "Không tìm thấy địa chỉ của trang.",
  "There is no internet connection.": "Không có kết nối internet.",
  "It refused the connection.": "Kết nối bị từ chối.",
  "It took too long to answer.": "Trang phản hồi quá lâu.",
  "Its certificate is not valid, so the connection isn’t private.": "Chứng chỉ của trang không hợp lệ nên kết nối không riêng tư.",
  "Something went wrong while loading it.": "Đã xảy ra lỗi khi tải trang."
 },
 "th": {
  "This page can’t be reached": "เข้าถึงหน้านี้ไม่ได้",
  "Its address could not be found.": "ไม่พบที่อยู่ของหน้านี้",
  "There is no internet connection.": "ไม่มีการเชื่อมต่ออินเทอร์เน็ต",
  "It refused the connection.": "การเชื่อมต่อถูกปฏิเสธ",
  "It took too long to answer.": "ใช้เวลาตอบกลับนานเกินไป",
  "Its certificate is not valid, so the connection isn’t private.": "ใบรับรองไม่ถูกต้อง การเชื่อมต่อจึงไม่เป็นส่วนตัว",
  "Something went wrong while loading it.": "เกิดข้อผิดพลาดขณะโหลดหน้านี้"
 },
 "ar": {
  "This page can’t be reached": "تعذّر الوصول إلى هذه الصفحة",
  "Its address could not be found.": "تعذّر العثور على عنوانها.",
  "There is no internet connection.": "لا يوجد اتصال بالإنترنت.",
  "It refused the connection.": "رُفض الاتصال.",
  "It took too long to answer.": "استغرق الرد وقتاً طويلاً جداً.",
  "Its certificate is not valid, so the connection isn’t private.": "شهادتها غير صالحة، لذا فالاتصال ليس خاصاً.",
  "Something went wrong while loading it.": "حدث خطأ أثناء تحميلها."
 },
 "en-x-pirate": {
  "This page can’t be reached": "This page can’t be reached",
  "Its address could not be found.": "Its address couldn't be found on any chart.",
  "There is no internet connection.": "There be no internet connection.",
  "It refused the connection.": "It refused the connection.",
  "It took too long to answer.": "It took too long to answer.",
  "Its certificate is not valid, so the connection isn’t private.": "Its certificate ain't valid, so the connection ain't private.",
  "Something went wrong while loading it.": "Somethin' went wrong while loadin' it."
 }
};

/* the best of them for a locale ("pt_BR.UTF-8", "zh-Hant-HK"); undefined: none of ours */
function match(locale) {
  const name = String(locale || '').split(/[.@:]/)[0].replace(/_/g, '-').toLowerCase(), base = name.split('-')[0];
  const codes = ['en', ...Object.keys(TEXTS)], exact = codes.find(c => c.toLowerCase() === name);
  if (exact) return exact;
  if (base === 'zh') return /-(hant|tw|hk|mo)/.test(name) && !name.includes('-hans') ? 'zh-TW' : 'zh-CN';
  if (base === 'in') return 'id';
  return codes.find(c => c.split('-')[0] === base);
}

/* WINE_UWP_LANGUAGE (a launcher's), else the computer's */
function language(env) {
  for (const l of [env.WINE_UWP_LANGUAGE, ...String(env.LANGUAGE || '').split(':')]) { const found = l && match(l); if (found) return found; }
  return match(env.LC_ALL || env.LC_MESSAGES || env.LANG) || 'en';
}

const shown = language(process.env);
module.exports = { match, language, code: shown, rtl: shown === 'ar', text: english => (TEXTS[shown] || {})[english] || english };
