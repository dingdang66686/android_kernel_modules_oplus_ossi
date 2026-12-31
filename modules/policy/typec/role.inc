        a=a.replace('if (typec_role == TYPEC_ROLE_UNKNOWN ||', '''/* This port currently has no OTG source path. */
	if (typec_role != TYPEC_ROLE_SNK)
		return -EOPNOTSUPP;

	if (typec_role == TYPEC_ROLE_UNKNOWN ||''',1)
