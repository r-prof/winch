# winch_trace_back() sees calls from R to C and back

    Code
      normalize_trace(trace)
    Output
              func library
      1    Rf_eval       R
      2 winch_call   winch
      3    Rf_eval       R
      4 winch_call   winch

