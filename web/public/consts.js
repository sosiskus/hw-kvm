// same consts as in common in c++
// web server
const MAX_URI_HANDLERS = 32;
const STACK_SIZE = 4096 * 8;
const QUERY_MAX_LENGTH = 512;
const SID_COOKIE_NAME = "sid";
const SID_COOKIE_PATH = "/";
const ROLE_COOKIE_NAME = "role";
const ROLE_COOKIE_ADMIN = "admin";
const ROLE_COOKIE_USER = "user";

// web URI params
const URI_PARAM_ERROR = "error";
const URI_POST_USERNAME = "username";
const URI_POST_PASSWORD = "password";
const URI_POST_WIFI_NAME = "wifi-name";
const URI_POST_WIFI_PASS = "wifi-pass";
const URI_POST_ADMIN_USER = "admin-user";
const URI_POST_ADMIN_PASS = "admin-pass";
const URI_POST_ADMIN_PASS2 = "admin-pass2";
const URI_POST_DEVICE_NAME = "device-name";

// web URI
const URI_FIRST_CONFIG = "/first-config";
const URI_LOGIN = "/login";
const URI_VIDEO_WS = "/ws";
const URI_MAIN = "/";
const URI_CONNECT = "/connect";
const URI_CONNECT_STATUS = "/connect-status";
const URI_ADMIN = "/admin";
const URI_LOGOUT = "/logout";
const URI_CHANGE_NAME = "/change-name";
const URI_GET_HOSTNAMES = "/api/hostnames";

// web errors
const ERR_INVALID_CREDS = "invalid";
const ERR_UNALLOWED = "unallowed";
const ERR_EMPTY = "empty";
const ERR_MISMATCH = "mismatch";
const ERR_UNKNOWN = "unknown";
const ERR_LOGGED_OUT = "logged_out";
const ERR_STORE_FAILED = "store_failed";
const ERR_WIFI_CONNECT = "wifi_connect_failed";
const ERR_INVALID_INPUT = "invalid_input";
const SUCCESS = "success";

const CAPTURE_WIDTH = 1280;
const CAPTURE_HEIGHT = 720;

// websocket
const WS_FULL_FRAME_ID = 0xFFFF;
// websocket INFO
const WS_MSG_PREFIX = "msg:";
const TILE_SIZE = 16;
const TILES_TOTAL = (CAPTURE_WIDTH / TILE_SIZE) * (CAPTURE_HEIGHT / TILE_SIZE);

// NEW consts
const ERROR_MESSAGES = {
    [ERR_INVALID_CREDS]: 'Invalid username or password.',
    [ERR_UNALLOWED]: 'Please log in to continue.',
    [ERR_EMPTY]: 'Please fill in all required fields.',
    [ERR_MISMATCH]: 'Passwords do not match.',
    [ERR_INVALID_INPUT]: 'Invalid input: check the name and password lengths and characters.',
    [ERR_STORE_FAILED]: 'Failed to save data into storage.',
    [ERR_WIFI_CONNECT]: 'Failed to connect to Wi-Fi. Please check your credentials and try again.',
    [ERR_LOGGED_OUT]: 'You have been logged out.',
    [ERR_UNKNOWN]: 'An unknown error occurred. Please try again later.'
};



function showErrorMessage(errorElementId) {
    const params = new URLSearchParams(window.location.search);
    const error = params.get(URI_PARAM_ERROR);

    const errorElement = document.getElementById(errorElementId);

    if (error && ERROR_MESSAGES[error]) {
        errorElement.textContent = ERROR_MESSAGES[error];
        errorElement.hidden = false;
        return false;
    }

    if (error && error === SUCCESS) {
        return true;
    }
}