function splitElevatedWindowResult(hwnds, result, failureCode, toDecimal) {
    const succeeded = [];
    const failed = [];
    const sent = new Set(hwnds.map(hwnd => String(toDecimal(hwnd))));
    const rejected = new Set(Array.isArray(result?.failed) ? result.failed.map(String) : []);
    const partial = result?.code === failureCode && rejected.size > 0 &&
        [...rejected].every(hwnd => sent.has(hwnd));
    for (const hwnd of hwnds) {
        const confirmed = result?.success === true || (partial && !rejected.has(String(toDecimal(hwnd))));
        (confirmed ? succeeded : failed).push(hwnd);
    }
    return { succeeded, failed };
}

module.exports = { splitElevatedWindowResult };
