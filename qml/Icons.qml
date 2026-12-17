pragma Singleton
import QtQuick

// 24x24 path data for SvgIcon.
QtObject {
    readonly property string folder: "M4 4h5.17c.53 0 1.04.21 1.41.59L12 6h8a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z"
    readonly property string folderOpen: "M4 4h5.17c.53 0 1.04.21 1.41.59L12 6h7a2 2 0 0 1 2 2v1H7.4a2 2 0 0 0-1.9 1.37L3 18.2V6a2 2 0 0 1 1-2zm3.5 7h14.1a1 1 0 0 1 .95 1.32l-2.1 6.3A2 2 0 0 1 18.55 20H3.9a.5.5 0 0 1-.48-.66l2.18-6.97A2 2 0 0 1 7.5 11z"
    readonly property string file: "M7 2h6.17c.53 0 1.04.21 1.41.59l4.83 4.83c.38.37.59.88.59 1.41V20a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2zm6 1.5V8a1 1 0 0 0 1 1h4.5z"
    readonly property string chevron: "M9.3 6.3a1 1 0 0 1 1.4 0l5 5a1 1 0 0 1 0 1.4l-5 5a1 1 0 0 1-1.4-1.4l4.3-4.3-4.3-4.3a1 1 0 0 1 0-1.4z"
    readonly property string close: "M6.3 6.3a1 1 0 0 1 1.4 0L12 10.6l4.3-4.3a1 1 0 1 1 1.4 1.4L13.4 12l4.3 4.3a1 1 0 0 1-1.4 1.4L12 13.4l-4.3 4.3a1 1 0 0 1-1.4-1.4L10.6 12 6.3 7.7a1 1 0 0 1 0-1.4z"
    readonly property string code: "M8.7 6.3a1 1 0 0 1 0 1.4L4.4 12l4.3 4.3a1 1 0 0 1-1.4 1.4l-5-5a1 1 0 0 1 0-1.4l5-5a1 1 0 0 1 1.4 0zm6.6 0a1 1 0 0 1 1.4 0l5 5a1 1 0 0 1 0 1.4l-5 5a1 1 0 0 1-1.4-1.4l4.3-4.3-4.3-4.3a1 1 0 0 1 0-1.4z"
    readonly property string warning: "M12 2a10 10 0 1 1 0 20 10 10 0 0 1 0-20zm0 4.5a1.2 1.2 0 0 0-1.2 1.2v5.1a1.2 1.2 0 0 0 2.4 0V7.7A1.2 1.2 0 0 0 12 6.5zm0 9.3a1.35 1.35 0 1 0 0 2.7 1.35 1.35 0 0 0 0-2.7z"
    readonly property string collapse: "M5 11h14a1 1 0 0 1 0 2H5a1 1 0 0 1 0-2z"
    readonly property string split: "M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zm0 2v14h6V5zm8 0v14h6V5z"
    readonly property string search: "M10 3a7 7 0 0 1 5.6 11.2l4.1 4.1a1 1 0 0 1-1.4 1.4l-4.1-4.1A7 7 0 1 1 10 3zm0 2a5 5 0 1 0 0 10 5 5 0 0 0 0-10z"
    readonly property string plus: "M12 4a1 1 0 0 1 1 1v6h6a1 1 0 0 1 0 2h-6v6a1 1 0 0 1-2 0v-6H5a1 1 0 0 1 0-2h6V5a1 1 0 0 1 1-1z"
    readonly property string bolt: "M13.5 2.2a.6.6 0 0 1 1 .6L13 9h5.4a.6.6 0 0 1 .5 1l-8.4 11.8a.6.6 0 0 1-1-.6L11 15H5.6a.6.6 0 0 1-.5-1z"
    readonly property string hash: "M10 3a1 1 0 0 1 1 1.1L10.7 8h3.6l.4-4.1a1 1 0 0 1 2 .2L16.3 8H19a1 1 0 0 1 0 2h-2.9l-.4 4H19a1 1 0 0 1 0 2h-3.5l-.5 4.1a1 1 0 0 1-2-.2l.4-3.9H9.8l-.5 4.1a1 1 0 0 1-2-.2l.4-3.9H5a1 1 0 0 1 0-2h2.9l.4-4H5a1 1 0 0 1 0-2h3.5L9 3.9A1 1 0 0 1 10 3zm.5 7-.4 4h3.6l.4-4z"
    readonly property string replace: "M4 5h9a1 1 0 0 1 0 2H4a1 1 0 0 1 0-2zm0 6h6a1 1 0 0 1 0 2H4a1 1 0 0 1 0-2zm11.3-1.7a1 1 0 0 1 1.4 0l3 3a1 1 0 0 1 0 1.4l-3 3a1 1 0 0 1-1.4-1.4l1.3-1.3H13a1 1 0 0 1 0-2h3.6l-1.3-1.3a1 1 0 0 1 0-1.4zM4 17h6a1 1 0 0 1 0 2H4a1 1 0 0 1 0-2z"
    readonly property string replaceAll: "M3 4h8a1 1 0 0 1 0 2H3a1 1 0 0 1 0-2zm0 5h5a1 1 0 0 1 0 2H3a1 1 0 0 1 0-2zm0 5h5a1 1 0 0 1 0 2H3a1 1 0 0 1 0-2zm0 5h8a1 1 0 0 1 0 2H3a1 1 0 0 1 0-2zm13.3-11.7a1 1 0 0 1 1.4 0l3 3a1 1 0 0 1 0 1.4l-3 3a1 1 0 0 1-1.4-1.4l1.3-1.3H11a1 1 0 0 1 0-2h5.6l-1.3-1.3a1 1 0 0 1 0-1.4z"
    readonly property string save: "M5 3h11.17c.53 0 1.04.21 1.41.59l2.83 2.83c.38.37.59.88.59 1.41V19a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zm2 2v4h8V5zm5 8a3 3 0 1 0 0 6 3 3 0 0 0 0-6z"
}
