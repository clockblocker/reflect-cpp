"""
Creates the boilerplate code in rfl/internal/cpp20/bind_to_tuple.hpp
"""


def _make_macro(num: int) -> str:
    fields = ", ".join((f"f{i+1}" for i in range(num)))
    return f"RFL_INTERNAL_TUPLE_VIEW_IF_YOU_SEE_AN_ERROR_REFER_TO_DOCUMENTATION_ON_C_ARRAYS({num}, {fields});"


def _generate_macros(minimum: int, maximum: int, depth: int = 0) -> str:
    if maximum <= minimum:
        return _make_macro(minimum)
    mid = int((minimum + maximum + 1) / 2)
    leg1 = _generate_macros(minimum, mid - 1, depth + 1)
    leg2 = _generate_macros(mid, maximum, depth + 1)
    return (
        "if constexpr(_num_fields < "
        + str(mid)
        + ") {\n"
        + "   " * (depth + 1)
        + leg1
        + "\n"
        + "   " * depth
        + "} else {\n"
        + "   " * (depth + 1)
        + leg2
        + "\n"
        + "   " * depth
        + "}"
    )


def _generate_bind_to_tuple_impl(maximum: int) -> str:
    macros = _generate_macros(1, maximum)
    return (
        f"""
template<class T, std::size_t _num_fields, class F>
constexpr decltype(auto) apply_to_fields_impl(T& _t, F&& _f) {{
    if constexpr(_num_fields == 0) {{
        if constexpr (std::is_same_v<std::remove_cvref_t<F>, BitfieldFreeTag>) {{
            (void)_f;
            return std::true_type{{}};
        }} else {{
            return std::forward<F>(_f)();
        }}
    }} else if constexpr(_num_fields > {maximum}) {{
        static_assert(
            rfl::always_false_v<T>,
            "\\n\\nThis error occurs for one of two reasons:\\n\\n"
            "1) You have created a struct with more than {maximum} fields, which is "
            "unsupported. Please split up your struct into several "
            "smaller structs and then use rfl::Flatten<...> to combine them. "
            "Refer "
            "to the documentation on rfl::Flatten<...> for details.\\n\\n"
            "2) You have added a custom constructor to your struct, which you "
            "shouldn't do either. Please refer to the sections on custom "
            "classes or custom parsers in the documentation "
            "for solutions to this problem.\\n\\n");
    }} else {{
"""
        + macros
        + """
    }
}
    """
    )


with open("generated_code_bind_to_tuple.cpp", "w", encoding="utf-8") as codefile:
    codefile.write(_generate_bind_to_tuple_impl(256))
